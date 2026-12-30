// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#include <agentinodata/CRemoteDesktopSessionManagerComp.h>


// Qt includes
#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QThread>
#include <QtCore/QTimer>
#include <QtCore/QUuid>

// ACF includes
#include <istd/CChangeNotifier.h>

#if defined(Q_OS_WIN)
#	ifndef WIN32_LEAN_AND_MEAN
#		define WIN32_LEAN_AND_MEAN
#	endif
#	include <windows.h>
#	include <userenv.h>
#	include <wtsapi32.h>
#	include <cstdlib>
#	pragma comment(lib, "userenv.lib")
#	pragma comment(lib, "wtsapi32.lib")
#endif


namespace agentinodata
{


namespace
{


bool StateFromWire(const QString& text, IRemoteDesktopController::SessionState& state)
{
	static const QMap<QString, IRemoteDesktopController::SessionState> states = {
		{QStringLiteral("waiting-confirmation"), IRemoteDesktopController::SS_WAITING_CONFIRMATION},
		{QStringLiteral("accepted"), IRemoteDesktopController::SS_ACCEPTED},
		{QStringLiteral("connected"), IRemoteDesktopController::SS_CONNECTED},
		{QStringLiteral("disconnected"), IRemoteDesktopController::SS_DISCONNECTED},
		{QStringLiteral("rejected"), IRemoteDesktopController::SS_REJECTED},
		{QStringLiteral("closed"), IRemoteDesktopController::SS_CLOSED}
	};

	const auto it = states.constFind(text);
	if (it == states.constEnd()){
		return false;
	}
	state = it.value();

	return true;
}


bool IsFinalState(IRemoteDesktopController::SessionState state)
{
	return state == IRemoteDesktopController::SS_REJECTED || state == IRemoteDesktopController::SS_CLOSED;
}


/**
	Shown to the user as is: printable characters only, bounded length.
*/
QString SanitizeOperatorName(const QString& name)
{
	QString retVal;
	for (const QChar character: name){
		if (character.isPrint()){
			retVal += character;
		}
	}

	return retVal.trimmed().left(100);
}


#if defined(Q_OS_WIN)

/**
	One argument for CommandLineToArgvW (the rules of the Microsoft C runtime).
*/
QString QuoteArgument(const QString& argument)
{
	if (!argument.isEmpty() && !argument.contains(QLatin1Char(' ')) && !argument.contains(QLatin1Char('\t'))
				&& !argument.contains(QLatin1Char('"'))){
		return argument;
	}

	QString retVal = QStringLiteral("\"");
	int backslashes = 0;
	for (const QChar character: argument){
		if (character == QLatin1Char('\\')){
			++backslashes;
			continue;
		}
		if (character == QLatin1Char('"')){
			retVal += QString(backslashes * 2 + 1, QLatin1Char('\\'));
		}
		else{
			retVal += QString(backslashes, QLatin1Char('\\'));
		}
		retVal += character;
		backslashes = 0;
	}
	retVal += QString(backslashes * 2, QLatin1Char('\\'));
	retVal += QLatin1Char('"');

	return retVal;
}


void CloseHandleIfValid(HANDLE& handle)
{
	if (handle != nullptr && handle != INVALID_HANDLE_VALUE){
		::CloseHandle(handle);
	}
	handle = nullptr;
}


/**
	Writes all of \p line to a pipe.
	\return False when the other end does not take it.
*/
bool WriteToPipe(HANDLE pipe, const QByteArray& line)
{
	const char* data = line.constData();
	qint64 left = line.size();
	while (left > 0){
		DWORD written = 0;
		if (!::WriteFile(pipe, data, DWORD(left), &written, nullptr) || written == 0){
			return false;
		}
		data += written;
		left -= written;
	}

	return true;
}


/**
	The message that hands the servers of the peer connection to the helper, ahead of every
	signal. On stdin and not on the command line: the TURN credentials are not for other
	processes to read.
*/
QByteArray IceServersMessage(const QList<IRemoteDesktopController::IceServer>& servers)
{
	QJsonArray list;
	for (const IRemoteDesktopController::IceServer& server: servers){
		QJsonObject item;
		item.insert(QStringLiteral("url"), server.url);
		if (!server.username.isEmpty()){
			item.insert(QStringLiteral("username"), server.username);
		}
		if (!server.credential.isEmpty()){
			item.insert(QStringLiteral("credential"), server.credential);
		}
		list.append(item);
	}

	QJsonObject message;
	message.insert(QStringLiteral("t"), QStringLiteral("config"));
	message.insert(QStringLiteral("iceServers"), list);

	return QJsonDocument(message).toJson(QJsonDocument::Compact) + '\n';
}


/**
	True when this process runs as LocalSystem (the agent service).
*/
bool IsLocalSystem()
{
	HANDLE token = nullptr;
	if (!::OpenProcessToken(::GetCurrentProcess(), TOKEN_QUERY, &token)){
		return false;
	}

	BYTE buffer[SECURITY_MAX_SID_SIZE + sizeof(TOKEN_USER)] = {};
	DWORD size = 0;
	bool retVal = false;
	if (::GetTokenInformation(token, TokenUser, buffer, sizeof(buffer), &size)){
		retVal = ::IsWellKnownSid(reinterpret_cast<TOKEN_USER*>(buffer)->User.Sid, WinLocalSystemSid) != FALSE;
	}
	::CloseHandle(token);

	return retVal;
}


/**
	The token of this process (LocalSystem) moved to \p sessionId. A helper started with it can
	open every desktop of that session: the logon, lock and UAC screens too, and the logon
	screen when nobody is logged on.
*/
HANDLE CreateSystemTokenForSession(DWORD sessionId, QString& errorMessage)
{
	HANDLE processToken = nullptr;
	if (!::OpenProcessToken(::GetCurrentProcess(), TOKEN_DUPLICATE | TOKEN_QUERY, &processToken)){
		errorMessage = QString("Unable to open the token of the agent: Win32 error %1").arg(::GetLastError());

		return nullptr;
	}

	HANDLE primaryToken = nullptr;
	const BOOL duplicated = ::DuplicateTokenEx(processToken, TOKEN_ALL_ACCESS, nullptr, SecurityImpersonation, TokenPrimary, &primaryToken);
	::CloseHandle(processToken);
	if (!duplicated){
		errorMessage = QString("Unable to duplicate the token of the agent: Win32 error %1").arg(::GetLastError());

		return nullptr;
	}

	// Needs SeTcbPrivilege, which LocalSystem has enabled.
	DWORD targetSession = sessionId;
	if (!::SetTokenInformation(primaryToken, TokenSessionId, &targetSession, sizeof(targetSession))){
		errorMessage = QString("Unable to move the token of the agent to session %1: Win32 error %2").arg(sessionId).arg(::GetLastError());
		::CloseHandle(primaryToken);

		return nullptr;
	}

	return primaryToken;
}


/**
	The name of the user logged on to the Windows session, empty when nobody is (the logon screen).
*/
QString SessionUserName(DWORD sessionId)
{
	QString retVal;

	LPWSTR buffer = nullptr;
	DWORD bytes = 0;
	if (::WTSQuerySessionInformationW(WTS_CURRENT_SERVER_HANDLE, sessionId, WTSUserName, &buffer, &bytes) && buffer != nullptr){
		retVal = QString::fromWCharArray(buffer).trimmed();
	}
	if (buffer != nullptr){
		::WTSFreeMemory(buffer);
	}

	return retVal;
}


/**
	The Windows session the helper is started in, when the agent is the service:
	- the console session when somebody is logged on to it (the screen of the computer);
	- otherwise the only active session of a user connected remotely (Remote Desktop): a user who
	  works on the computer over Remote Desktop leaves the logon screen on the console;
	- otherwise the console session, its logon screen: with several remote users none is guessed.
	Only an active session is taken: a disconnected one has no screen to show.
	\param description Says in the log which session it is and why.
*/
bool ChooseSession(DWORD& sessionId, QString& description, QString& errorMessage)
{
	const DWORD consoleSession = ::WTSGetActiveConsoleSessionId();
	if (consoleSession != 0xFFFFFFFF){
		const QString consoleUser = SessionUserName(consoleSession);
		if (!consoleUser.isEmpty()){
			sessionId = consoleSession;
			description = QString("the console session %1 of '%2'").arg(consoleSession).arg(consoleUser);

			return true;
		}
	}

	QList<QPair<DWORD, QString>> remoteSessions;
	PWTS_SESSION_INFOW sessions = nullptr;
	DWORD count = 0;
	if (::WTSEnumerateSessionsW(WTS_CURRENT_SERVER_HANDLE, 0, 1, &sessions, &count)){
		for (DWORD index = 0; index < count; ++index){
			const WTS_SESSION_INFOW& session = sessions[index];
			// Session 0 is the one of the services, it has no user desktop.
			if (session.State != WTSActive || session.SessionId == 0 || session.SessionId == consoleSession){
				continue;
			}
			const QString userName = SessionUserName(session.SessionId);
			if (!userName.isEmpty()){
				remoteSessions.append(qMakePair(session.SessionId, userName));
			}
		}
		::WTSFreeMemory(sessions);
	}

	if (remoteSessions.count() == 1){
		sessionId = remoteSessions.first().first;
		description = QString("the remote session %1 of '%2', nobody is logged on to the console").arg(sessionId).arg(remoteSessions.first().second);

		return true;
	}

	if (consoleSession == 0xFFFFFFFF){
		errorMessage = QStringLiteral("No session is attached to the console");

		return false;
	}

	sessionId = consoleSession;
	description = QString("the logon screen of the console session %1").arg(consoleSession);
	if (remoteSessions.count() > 1){
		description += QString(", %1 users are connected remotely and none of them is chosen").arg(remoteSessions.count());
	}

	return true;
}


/**
	Start \p commandLine with the two pipe ends as its only inherited handles: as LocalSystem in
	the session ChooseSession() takes when the agent is the service, otherwise as the agent
	itself in its own session (an agent started by hand cannot start a process in another one).
	\param sessionDescription Which session the helper is started in, for the log.
*/
bool LaunchHelperInSession(
			const QString& program,
			const QString& commandLine,
			HANDLE childStdin,
			HANDLE childStdout,
			HANDLE& processHandle,
			QString& sessionDescription,
			QString& errorMessage)
{
	HANDLE primaryToken = nullptr;
	if (IsLocalSystem()){
		DWORD sessionId = 0;
		if (!ChooseSession(sessionId, sessionDescription, errorMessage)){
			return false;
		}

		primaryToken = CreateSystemTokenForSession(sessionId, errorMessage);
		if (primaryToken == nullptr){
			return false;
		}
	}
	else{
		DWORD ownSession = 0;
		::ProcessIdToSessionId(::GetCurrentProcessId(), &ownSession);
		// A service under another account: the session of the services has no screen
		if (ownSession == 0){
			errorMessage = QStringLiteral("The agent runs as a service, but not as LocalSystem: it cannot start the helper on the screen of a user");

			return false;
		}
		sessionDescription = QString("the session %1 of the agent").arg(ownSession);
	}

	void* environment = nullptr;
	if (primaryToken != nullptr && !::CreateEnvironmentBlock(&environment, primaryToken, FALSE)){
		environment = nullptr;
	}

	HANDLE inheritedHandles[2] = {childStdin, childStdout};

	STARTUPINFOEXW startupInfo{};
	startupInfo.StartupInfo.cb = sizeof(startupInfo);
	startupInfo.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
	startupInfo.StartupInfo.hStdInput = childStdin;
	startupInfo.StartupInfo.hStdOutput = childStdout;
	startupInfo.StartupInfo.hStdError = nullptr;
	wchar_t desktop[] = L"winsta0\\default";
	startupInfo.StartupInfo.lpDesktop = desktop;

	SIZE_T attributeListSize = 0;
	::InitializeProcThreadAttributeList(nullptr, 1, 0, &attributeListSize);
	startupInfo.lpAttributeList = static_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(std::malloc(attributeListSize));
	const bool attributesReady = startupInfo.lpAttributeList != nullptr
				&& ::InitializeProcThreadAttributeList(startupInfo.lpAttributeList, 1, 0, &attributeListSize)
				&& ::UpdateProcThreadAttribute(
							startupInfo.lpAttributeList,
							0,
							PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
							inheritedHandles,
							sizeof(inheritedHandles),
							nullptr,
							nullptr);

	BOOL created = FALSE;
	DWORD createError = 0;
	PROCESS_INFORMATION processInfo{};
	if (attributesReady){
		std::wstring commandLineBuffer = commandLine.toStdWString();
		commandLineBuffer.push_back(L'\0'); // CreateProcess* requires a writable buffer
		const std::wstring applicationName = QDir::toNativeSeparators(program).toStdWString();
		const std::wstring workingDirectory = QDir::toNativeSeparators(QFileInfo(program).absolutePath()).toStdWString();
		const DWORD flags = CREATE_UNICODE_ENVIRONMENT | EXTENDED_STARTUPINFO_PRESENT | CREATE_NO_WINDOW;

		if (primaryToken != nullptr){
			created = ::CreateProcessAsUserW(
						primaryToken,
						applicationName.c_str(),
						commandLineBuffer.data(),
						nullptr,
						nullptr,
						TRUE,
						flags,
						environment,
						workingDirectory.c_str(),
						&startupInfo.StartupInfo,
						&processInfo);
		}
		else{
			created = ::CreateProcessW(
						applicationName.c_str(),
						commandLineBuffer.data(),
						nullptr,
						nullptr,
						TRUE,
						flags,
						nullptr,
						workingDirectory.c_str(),
						&startupInfo.StartupInfo,
						&processInfo);
		}
		createError = ::GetLastError();
	}
	else{
		createError = ::GetLastError();
	}

	if (startupInfo.lpAttributeList != nullptr){
		::DeleteProcThreadAttributeList(startupInfo.lpAttributeList);
		std::free(startupInfo.lpAttributeList);
	}
	if (environment != nullptr){
		::DestroyEnvironmentBlock(environment);
	}
	CloseHandleIfValid(primaryToken);

	if (!created){
		errorMessage = QString("Unable to start '%1': Win32 error %2").arg(QDir::toNativeSeparators(program)).arg(createError);

		return false;
	}

	::CloseHandle(processInfo.hThread);
	processHandle = processInfo.hProcess;

	return true;
}

#endif // Q_OS_WIN


} // namespace


// public methods

// reimplemented (agentinodata::IRemoteDesktopController)

QByteArray CRemoteDesktopSessionManagerComp::OpenSession(const OpenOptions& options, bool& unattended, QString& errorMessage)
{
	QByteArray retVal;
	unattended = false;

	RunOnComponentThread([&](){
		retVal = OpenSessionOnOwnThread(options, unattended, errorMessage);
	});

	return retVal;
}


bool CRemoteDesktopSessionManagerComp::SendSignal(const QByteArray& sessionId, const QString& data)
{
	const QByteArray utf8 = data.toUtf8();
	if (utf8.size() > MaxSignalBytes){
		SendErrorMessage(0, QString("Remote desktop session '%1': signaling message is too large").arg(QString(sessionId)), "CRemoteDesktopSessionManagerComp");

		return false;
	}

	// Only well-formed JSON objects reach the helper, re-serialized on one line.
	QJsonParseError parseError;
	const QJsonDocument document = QJsonDocument::fromJson(utf8, &parseError);
	if (parseError.error != QJsonParseError::NoError || !document.isObject()){
		SendErrorMessage(0, QString("Remote desktop session '%1': invalid signaling message").arg(QString(sessionId)), "CRemoteDesktopSessionManagerComp");

		return false;
	}

	QJsonObject message;
	message.insert(QStringLiteral("t"), QStringLiteral("signal"));
	message.insert(QStringLiteral("data"), document.object());
	const QByteArray line = QJsonDocument(message).toJson(QJsonDocument::Compact) + '\n';

	bool retVal = false;
	RunOnComponentThread([&](){
		retVal = WriteMessageOnOwnThread(sessionId, line);
	});

	return retVal;
}


bool CRemoteDesktopSessionManagerComp::CloseSession(const QByteArray& sessionId)
{
	QJsonObject message;
	message.insert(QStringLiteral("t"), QStringLiteral("close"));
	message.insert(QStringLiteral("reason"), QStringLiteral("operator"));
	const QByteArray line = QJsonDocument(message).toJson(QJsonDocument::Compact) + '\n';

	bool retVal = false;
	RunOnComponentThread([&](){
		{
			QMutexLocker locker(&m_mutex);
			Session* sessionPtr = m_sessionMap.value(sessionId, nullptr);
			if (sessionPtr == nullptr){
				return;
			}
			if (!sessionPtr->active){
				retVal = true;

				return;
			}
		}

		WriteMessageOnOwnThread(sessionId, line);
		retVal = true;

#if defined(Q_OS_WIN)
		// A helper that does not react in time is terminated; its exit ends the session.
		QTimer::singleShot(CloseGraceMs, this, [this, sessionId](){
			QMutexLocker locker(&m_mutex);
			Session* sessionPtr = m_sessionMap.value(sessionId, nullptr);
			if (sessionPtr != nullptr && sessionPtr->processHandle != nullptr
						&& ::WaitForSingleObject(sessionPtr->processHandle, 0) == WAIT_TIMEOUT){
				SendWarningMessage(0, QString("Remote desktop session '%1': helper did not exit, terminating it").arg(QString(sessionId)), "CRemoteDesktopSessionManagerComp");
				::TerminateProcess(sessionPtr->processHandle, 1);
			}
		});
#endif
	});

	SendInfoMessage(0, QString("Remote desktop session '%1': close requested").arg(QString(sessionId)), "CRemoteDesktopSessionManagerComp");

	return retVal;
}


QList<IRemoteDesktopController::Event> CRemoteDesktopSessionManagerComp::GetEvents(
			const QByteArray& sessionId,
			qint64 fromSequence,
			qint64& nextSequence,
			SessionState& state,
			bool& active) const
{
	QList<Event> retVal;

	QMutexLocker locker(&m_mutex);

	const Session* sessionPtr = m_sessionMap.value(sessionId, nullptr);
	if (sessionPtr == nullptr){
		nextSequence = fromSequence;
		state = SS_CLOSED;
		active = false;

		return retVal;
	}

	for (const Event& event: sessionPtr->events){
		if (event.sequence >= fromSequence){
			retVal.append(event);
		}
	}

	nextSequence = sessionPtr->nextSequence;
	state = sessionPtr->state;
	active = sessionPtr->active;

	return retVal;
}


// reimplemented (icomp::CComponentBase)

void CRemoteDesktopSessionManagerComp::OnComponentDestroyed()
{
	QMutexLocker locker(&m_mutex);

	const QList<QByteArray> sessionIds = m_sessionMap.keys();
	for (const QByteArray& sessionId: sessionIds){
		RemoveSession(sessionId);
	}

	locker.unlock();

	BaseClass::OnComponentDestroyed();
}


// private methods

template <class Func>
void CRemoteDesktopSessionManagerComp::RunOnComponentThread(Func func)
{
	if (QThread::currentThread() == thread()){
		func();

		return;
	}

	// The application thread runs its event loop while workers serve requests (same
	// reasoning as CTerminalSessionManagerComp::RunOnComponentThread).
	QMetaObject::invokeMethod(this, func, Qt::BlockingQueuedConnection);
}


QString CRemoteDesktopSessionManagerComp::HelperPath() const
{
	const QString configured = m_helperPathAttrPtr.IsValid() ? QString(*m_helperPathAttrPtr) : QString();
	const QString path = configured.isEmpty() ? QStringLiteral("AgentinoDesktopHost.exe") : configured;
	if (QDir::isAbsolutePath(path)){
		return path;
	}

	return QDir(QCoreApplication::applicationDirPath()).absoluteFilePath(path);
}


bool CRemoteDesktopSessionManagerComp::IsUnattendedAllowedLocally()
{
#if defined(Q_OS_WIN)
	DWORD value = 0;
	DWORD size = sizeof(value);
	const LSTATUS status = ::RegGetValueW(
				HKEY_LOCAL_MACHINE,
				L"SOFTWARE\\ImagingTools\\Agentino\\RemoteDesktop",
				L"AllowUnattended",
				RRF_RT_REG_DWORD,
				nullptr,
				&value,
				&size);

	return status == ERROR_SUCCESS && value == 1;
#else
	return false;
#endif
}


void CRemoteDesktopSessionManagerComp::SendSecureAttentionSequence(const QByteArray& sessionId, const Session& session)
{
	if (session.viewOnly){
		SendWarningMessage(0, QString("Remote desktop session '%1': Ctrl+Alt+Del refused in a view-only session").arg(QString(sessionId)), "CRemoteDesktopSessionManagerComp");

		return;
	}

#if defined(Q_OS_WIN)
	// SendSAS (sas.dll) is honoured for a service running as LocalSystem when the policy
	// SoftwareSASGeneration allows services (1 or 3); otherwise Windows ignores it silently.
	using SendSasFunction = void (WINAPI*)(BOOL);
	static const SendSasFunction sendSas = []() -> SendSasFunction {
		const HMODULE module = ::LoadLibraryExW(L"sas.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
		if (module == nullptr){
			return nullptr;
		}

		return reinterpret_cast<SendSasFunction>(reinterpret_cast<void*>(::GetProcAddress(module, "SendSAS")));
	}();
	if (sendSas == nullptr){
		SendWarningMessage(0, QString("Remote desktop session '%1': Ctrl+Alt+Del is not available (sas.dll)").arg(QString(sessionId)), "CRemoteDesktopSessionManagerComp");

		return;
	}

	DWORD policy = 0;
	DWORD size = sizeof(policy);
	const bool policyAllows = ::RegGetValueW(
				HKEY_LOCAL_MACHINE,
				L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Policies\\System",
				L"SoftwareSASGeneration",
				RRF_RT_REG_DWORD,
				nullptr,
				&policy,
				&size) == ERROR_SUCCESS && (policy == 1 || policy == 3);
	if (!policyAllows || !IsLocalSystem()){
		SendWarningMessage(
					0,
					QString("Remote desktop session '%1': Ctrl+Alt+Del is ignored by Windows unless the agent runs as a service and the policy SoftwareSASGeneration allows services").arg(QString(sessionId)),
					"CRemoteDesktopSessionManagerComp");
	}

	sendSas(FALSE);
	SendInfoMessage(0, QString("Remote desktop session '%1': Ctrl+Alt+Del sent").arg(QString(sessionId)), "CRemoteDesktopSessionManagerComp");
#else
	Q_UNUSED(sessionId);
#endif
}


#if defined(Q_OS_WIN)

QByteArray CRemoteDesktopSessionManagerComp::OpenSessionOnOwnThread(const OpenOptions& options, bool& unattended, QString& errorMessage)
{
	{
		QMutexLocker locker(&m_mutex);
		for (const Session* sessionPtr: std::as_const(m_sessionMap)){
			if (sessionPtr->active){
				errorMessage = QStringLiteral("Unable to open remote desktop session: another session is active on this computer");
				SendErrorMessage(0, errorMessage, "CRemoteDesktopSessionManagerComp");

				return QByteArray();
			}
		}
	}

	const QString program = HelperPath();
	if (!QFileInfo::exists(program)){
		errorMessage = QString("Unable to open remote desktop session: '%1' not found").arg(QDir::toNativeSeparators(program));
		SendErrorMessage(0, errorMessage, "CRemoteDesktopSessionManagerComp");

		return QByteArray();
	}

	QStringList arguments;
	const QString operatorName = SanitizeOperatorName(options.operatorName);
	if (!operatorName.isEmpty()){
		arguments << QStringLiteral("--operator") << operatorName;
	}
	if (options.viewOnly){
		arguments << QStringLiteral("--view-only");
	}
	// Without confirmation only when this computer allows it, whatever the server asked for.
	unattended = options.unattended && IsUnattendedAllowedLocally();
	if (unattended){
		arguments << QStringLiteral("--no-confirmation");
	}
	else if (options.unattended){
		SendInfoMessage(0, QStringLiteral("Remote desktop: unattended access is not allowed on this computer, the user is asked"), "CRemoteDesktopSessionManagerComp");
	}
	const int confirmTimeout = m_confirmTimeoutAttrPtr.IsValid() ? *m_confirmTimeoutAttrPtr : 30;
	arguments << QStringLiteral("--confirm-timeout") << QString::number(qMax(5, confirmTimeout));
	const int idleTimeout = m_idleTimeoutAttrPtr.IsValid() ? *m_idleTimeoutAttrPtr : 120;
	arguments << QStringLiteral("--idle-timeout") << QString::number(qMax(0, idleTimeout));

	QString commandLine = QuoteArgument(QDir::toNativeSeparators(program));
	for (const QString& argument: arguments){
		commandLine += QLatin1Char(' ') + QuoteArgument(argument);
	}

	// Our ends are not inheritable; the child's ends are, but only the two listed in
	// PROC_THREAD_ATTRIBUTE_HANDLE_LIST are actually passed.
	SECURITY_ATTRIBUTES securityAttributes{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
	HANDLE stdinRead = nullptr;
	HANDLE stdinWrite = nullptr;
	HANDLE stdoutRead = nullptr;
	HANDLE stdoutWrite = nullptr;
	if (!::CreatePipe(&stdinRead, &stdinWrite, &securityAttributes, 64 * 1024)
				|| !::CreatePipe(&stdoutRead, &stdoutWrite, &securityAttributes, 256 * 1024)){
		errorMessage = QString("Unable to open remote desktop session: pipes not created (Win32 error %1)").arg(::GetLastError());
		CloseHandleIfValid(stdinRead);
		CloseHandleIfValid(stdinWrite);
		SendErrorMessage(0, errorMessage, "CRemoteDesktopSessionManagerComp");

		return QByteArray();
	}
	::SetHandleInformation(stdinWrite, HANDLE_FLAG_INHERIT, 0);
	::SetHandleInformation(stdoutRead, HANDLE_FLAG_INHERIT, 0);

	HANDLE processHandle = nullptr;
	QString sessionDescription;
	const bool launched = LaunchHelperInSession(program, commandLine, stdinRead, stdoutWrite, processHandle, sessionDescription, errorMessage);
	// The child has its own copies now (or failed to start).
	CloseHandleIfValid(stdinRead);
	CloseHandleIfValid(stdoutWrite);
	if (!launched){
		CloseHandleIfValid(stdinWrite);
		CloseHandleIfValid(stdoutRead);
		errorMessage = QStringLiteral("Unable to open remote desktop session: ") + errorMessage;
		SendErrorMessage(0, errorMessage, "CRemoteDesktopSessionManagerComp");

		return QByteArray();
	}

	// Ahead of every signal: the helper takes the servers for the connections it makes.
	if (!options.iceServers.isEmpty() && !WriteToPipe(stdinWrite, IceServersMessage(options.iceServers))){
		SendWarningMessage(0, QString("Remote desktop: the servers of the connection not passed to the helper (Win32 error %1), the local network only").arg(::GetLastError()), "CRemoteDesktopSessionManagerComp");
	}

	const QByteArray sessionId = QByteArrayLiteral("rd-") + QUuid::createUuid().toByteArray(QUuid::Id128);

	QMutexLocker locker(&m_mutex);

	Session* sessionPtr = new Session;
	sessionPtr->viewOnly = options.viewOnly;
	sessionPtr->processHandle = processHandle;
	sessionPtr->stdinWrite = stdinWrite;
	sessionPtr->stdoutRead = stdoutRead;
	m_sessionMap.insert(sessionId, sessionPtr);

	// Handlers look the session up by id: once removed, a queued handler does nothing.
	sessionPtr->readerThreadPtr.SetPtr(new CTerminalPtyReaderThread(stdoutRead, this));
	connect(sessionPtr->readerThreadPtr.GetPtr(), &CTerminalPtyReaderThread::DataRead, this,
				[this, sessionId](const QByteArray& data){
		OnHelperOutput(sessionId, data);
	});
	sessionPtr->readerThreadPtr->start();

	sessionPtr->exitNotifierPtr.SetPtr(new QWinEventNotifier(processHandle, this));
	connect(sessionPtr->exitNotifierPtr.GetPtr(), &QWinEventNotifier::activated, this,
				[this, sessionId](){
		OnHelperExited(sessionId);
	});

	SetState(sessionId, *sessionPtr, SS_STARTING, QString());

	SendInfoMessage(
				0,
				QString("Remote desktop session '%1' started for '%2'%3%4 in %5")
							.arg(QString(sessionId), operatorName,
										options.viewOnly ? QStringLiteral(" (view only)") : QString(),
										unattended ? QStringLiteral(" (unattended)") : QString(),
										sessionDescription),
				"CRemoteDesktopSessionManagerComp");

	return sessionId;
}


bool CRemoteDesktopSessionManagerComp::WriteMessageOnOwnThread(const QByteArray& sessionId, const QByteArray& line)
{
	HANDLE stdinWrite = nullptr;
	{
		QMutexLocker locker(&m_mutex);
		Session* sessionPtr = m_sessionMap.value(sessionId, nullptr);
		if (sessionPtr == nullptr || !sessionPtr->active || sessionPtr->stdinWrite == nullptr){
			return false;
		}
		stdinWrite = sessionPtr->stdinWrite;
	}

	// The handle is closed on this thread only, so it stays valid without the lock.
	if (!WriteToPipe(stdinWrite, line)){
		SendWarningMessage(0, QString("Remote desktop session '%1': helper does not accept input (Win32 error %2)").arg(QString(sessionId)).arg(::GetLastError()), "CRemoteDesktopSessionManagerComp");

		return false;
	}

	return true;
}


void CRemoteDesktopSessionManagerComp::OnHelperExited(const QByteArray& sessionId)
{
	QMutexLocker locker(&m_mutex);

	Session* sessionPtr = m_sessionMap.value(sessionId, nullptr);
	if (sessionPtr == nullptr){
		return;
	}
	sessionPtr->exitNotifierPtr->setEnabled(false);

	DWORD exitCode = 0;
	::GetExitCodeProcess(sessionPtr->processHandle, &exitCode);

	SendInfoMessage(0, QString("Remote desktop session '%1': helper exited with code %2").arg(QString(sessionId)).arg(exitCode), "CRemoteDesktopSessionManagerComp");

	// The last lines of the helper (its final state with the reason) may still be on their way
	// through the reader thread: give them a moment before ending the session here.
	QTimer::singleShot(500, this, [this, sessionId, exitCode](){
		QMutexLocker exitLocker(&m_mutex);
		Session* liveSessionPtr = m_sessionMap.value(sessionId, nullptr);
		if (liveSessionPtr != nullptr && liveSessionPtr->active){
			SetState(sessionId, *liveSessionPtr, SS_CLOSED, QString("helper-exited:%1").arg(exitCode));
		}
	});
}


void CRemoteDesktopSessionManagerComp::RemoveSession(const QByteArray& sessionId)
{
	Session* sessionPtr = m_sessionMap.take(sessionId);
	if (sessionPtr == nullptr){
		return;
	}

	if (sessionPtr->exitNotifierPtr.IsValid()){
		sessionPtr->exitNotifierPtr->setEnabled(false);
		sessionPtr->exitNotifierPtr.SetPtr(nullptr);
	}

	// End of input makes the helper exit; its output pipe then breaks and the reader ends.
	CloseHandleIfValid(sessionPtr->stdinWrite);
	if (sessionPtr->processHandle != nullptr){
		if (::WaitForSingleObject(sessionPtr->processHandle, 3000) == WAIT_TIMEOUT){
			::TerminateProcess(sessionPtr->processHandle, 1);
			::WaitForSingleObject(sessionPtr->processHandle, 1000);
		}
		CloseHandleIfValid(sessionPtr->processHandle);
	}
	if (sessionPtr->readerThreadPtr.IsValid()){
		sessionPtr->readerThreadPtr->wait(2000);
		sessionPtr->readerThreadPtr.SetPtr(nullptr);
	}
	CloseHandleIfValid(sessionPtr->stdoutRead);

	delete sessionPtr;
}

#else // Q_OS_WIN

QByteArray CRemoteDesktopSessionManagerComp::OpenSessionOnOwnThread(const OpenOptions& /*options*/, bool& unattended, QString& errorMessage)
{
	unattended = false;
	errorMessage = QStringLiteral("Remote desktop is not supported on this platform yet");
	SendErrorMessage(0, errorMessage, "CRemoteDesktopSessionManagerComp");

	return QByteArray();
}


bool CRemoteDesktopSessionManagerComp::WriteMessageOnOwnThread(const QByteArray& /*sessionId*/, const QByteArray& /*line*/)
{
	return false;
}


void CRemoteDesktopSessionManagerComp::OnHelperExited(const QByteArray& /*sessionId*/)
{
}


void CRemoteDesktopSessionManagerComp::RemoveSession(const QByteArray& sessionId)
{
	delete m_sessionMap.take(sessionId);
}

#endif // Q_OS_WIN


void CRemoteDesktopSessionManagerComp::OnHelperOutput(const QByteArray& sessionId, const QByteArray& data)
{
	QMutexLocker locker(&m_mutex);

	Session* sessionPtr = m_sessionMap.value(sessionId, nullptr);
	if (sessionPtr == nullptr){
		return;
	}

	sessionPtr->pendingOutput.append(data);
	for (;;){
		const qsizetype end = sessionPtr->pendingOutput.indexOf('\n');
		if (end < 0){
			break;
		}
		const QByteArray line = sessionPtr->pendingOutput.left(end).trimmed();
		sessionPtr->pendingOutput.remove(0, end + 1);
		if (!line.isEmpty()){
			OnHelperLine(sessionId, *sessionPtr, line);
		}
		// OnHelperLine never removes the session, so sessionPtr stays valid.
	}

	if (sessionPtr->pendingOutput.size() > MaxLineBytes){
		SendErrorMessage(0, QString("Remote desktop session '%1': helper output line too long, dropped").arg(QString(sessionId)), "CRemoteDesktopSessionManagerComp");
		sessionPtr->pendingOutput.clear();
	}
}


void CRemoteDesktopSessionManagerComp::OnHelperLine(const QByteArray& sessionId, Session& session, const QByteArray& line)
{
	const QJsonDocument document = QJsonDocument::fromJson(line);
	if (!document.isObject()){
		SendWarningMessage(0, QString("Remote desktop session '%1': unexpected helper output").arg(QString(sessionId)), "CRemoteDesktopSessionManagerComp");

		return;
	}

	const QJsonObject message = document.object();
	const QString type = message.value(QStringLiteral("t")).toString();
	if (type == QStringLiteral("log")){
		SendInfoMessage(0, QString("Remote desktop '%1': %2").arg(QString(sessionId), message.value(QStringLiteral("text")).toString()), "AgentinoDesktopHost");
	}
	else if (type == QStringLiteral("state")){
		SessionState state = SS_STARTING;
		if (!StateFromWire(message.value(QStringLiteral("state")).toString(), state)){
			return;
		}
		if (!session.active){
			return; // already ended (e.g. by the exit of the helper)
		}
		const QString reason = message.value(QStringLiteral("reason")).toString();
		SetState(sessionId, session, state, reason);

		SendInfoMessage(
					0,
					QString("Remote desktop session '%1': %2%3")
								.arg(QString(sessionId), message.value(QStringLiteral("state")).toString(),
											reason.isEmpty() ? QString() : QStringLiteral(" (") + reason + QLatin1Char(')')),
					"CRemoteDesktopSessionManagerComp");
	}
	else if (type == QStringLiteral("sas")){
		if (session.active){
			SendSecureAttentionSequence(sessionId, session);
		}
	}
	else if (type == QStringLiteral("signal")){
		if (!session.active || !message.value(QStringLiteral("data")).isObject()){
			return;
		}
		Event event;
		event.kind = EK_SIGNAL;
		event.data = QString::fromUtf8(QJsonDocument(message.value(QStringLiteral("data")).toObject()).toJson(QJsonDocument::Compact));
		AppendEvent(sessionId, session, event);
	}
}


void CRemoteDesktopSessionManagerComp::SetState(const QByteArray& sessionId, Session& session, SessionState state, const QString& reason)
{
	session.state = state;
	const bool ended = IsFinalState(state);
	if (ended){
		session.active = false;
	}

	Event event;
	event.kind = EK_STATE;
	event.state = state;
	event.reason = reason;
	AppendEvent(sessionId, session, event);

	if (ended){
		ScheduleRemoval(sessionId);
	}
}


void CRemoteDesktopSessionManagerComp::AppendEvent(const QByteArray& sessionId, Session& session, const Event& event)
{
	Event stored = event;
	stored.sequence = session.nextSequence++;
	session.events.append(stored);

	while (session.events.count() > MaxSessionEvents){
		session.events.removeFirst();
		session.firstSequence = session.events.first().sequence;
	}

	// Wake the GraphQL publishers (CRemoteDesktopEventsPublisherComp).
	istd::IChangeable::ChangeSet changeSet(istd::IChangeable::CF_ANY);
	changeSet.SetChangeInfo(CN_REMOTE_DESKTOP_EVENTS_CHANGED, QVariant(sessionId));
	istd::CChangeNotifier notifier(this, &changeSet);
}


void CRemoteDesktopSessionManagerComp::ScheduleRemoval(const QByteArray& sessionId)
{
	QTimer::singleShot(EndedSessionKeepMs, this, [this, sessionId](){
		QMutexLocker locker(&m_mutex);
		RemoveSession(sessionId);
	});
}


} // namespace agentinodata
