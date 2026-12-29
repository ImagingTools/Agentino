// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#include <agentinodata/CDesktopHostProcess.h>


// Qt includes
#include <QtCore/QDir>
#include <QtCore/QFileInfo>

#if defined(Q_OS_WIN)
	// ACF includes
#	include <istd/TDelPtr.h>

	// Agentino includes
#	include <agentinodata/CTerminalSessionManagerComp.h> // CTerminalPtyReaderThread

#	ifndef WIN32_LEAN_AND_MEAN
#		define WIN32_LEAN_AND_MEAN
#	endif
#	include <windows.h>
#	include <userenv.h>
#	include <wtsapi32.h>
#	include <cstdlib>
#	pragma comment(lib, "userenv.lib")
#	pragma comment(lib, "wtsapi32.lib")
#else
#	include <QtCore/QDirIterator>
#	include <QtCore/QMap>
#	include <QtCore/QFile>
#	include <QtCore/QProcess>
#	include <QtCore/QProcessEnvironment>
#	include <grp.h>
#	include <pwd.h>
#	include <sys/stat.h>
#	include <unistd.h>
#endif


namespace agentinodata
{


namespace
{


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
	Writes all of \p data to a pipe.
	\return False when the other end does not take it.
*/
bool WriteToPipe(HANDLE pipe, const QByteArray& data)
{
	const char* bytes = data.constData();
	qint64 left = data.size();
	while (left > 0){
		DWORD written = 0;
		if (!::WriteFile(pipe, bytes, DWORD(left), &written, nullptr) || written == 0){
			return false;
		}
		bytes += written;
		left -= written;
	}

	return true;
}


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


class CWinDesktopHostProcess: public CDesktopHostProcess
{
public:
	~CWinDesktopHostProcess() override
	{
		Stop(3000);
	}

	// reimplemented (CDesktopHostProcess)
	bool Start(const QString& program, const QStringList& arguments, QString& sessionDescription, QString& errorMessage) override
	{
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
			errorMessage = QString("pipes not created (Win32 error %1)").arg(::GetLastError());
			CloseHandleIfValid(stdinRead);
			CloseHandleIfValid(stdinWrite);

			return false;
		}
		::SetHandleInformation(stdinWrite, HANDLE_FLAG_INHERIT, 0);
		::SetHandleInformation(stdoutRead, HANDLE_FLAG_INHERIT, 0);

		HANDLE processHandle = nullptr;
		const bool launched = LaunchHelperInSession(program, commandLine, stdinRead, stdoutWrite, processHandle, sessionDescription, errorMessage);
		// The child has its own copies now (or failed to start).
		CloseHandleIfValid(stdinRead);
		CloseHandleIfValid(stdoutWrite);
		if (!launched){
			CloseHandleIfValid(stdinWrite);
			CloseHandleIfValid(stdoutRead);

			return false;
		}

		m_processHandle = processHandle;
		m_stdinWrite = stdinWrite;
		m_stdoutRead = stdoutRead;

		m_readerThreadPtr.SetPtr(new CTerminalPtyReaderThread(stdoutRead));
		connect(m_readerThreadPtr.GetPtr(), &CTerminalPtyReaderThread::DataRead, this, &CDesktopHostProcess::OutputRead);
		m_readerThreadPtr->start();

		m_exitNotifierPtr.SetPtr(new QWinEventNotifier(processHandle));
		connect(m_exitNotifierPtr.GetPtr(), &QWinEventNotifier::activated, this, [this](){
			m_exitNotifierPtr->setEnabled(false);
			Q_EMIT Exited();
		});

		return true;
	}

	bool Write(const QByteArray& data, QString& errorMessage) override
	{
		if (m_stdinWrite == nullptr){
			errorMessage = QStringLiteral("the helper does not run");

			return false;
		}
		if (!WriteToPipe(m_stdinWrite, data)){
			errorMessage = QString("Win32 error %1").arg(::GetLastError());

			return false;
		}

		return true;
	}

	bool IsRunning() const override
	{
		return m_processHandle != nullptr && ::WaitForSingleObject(m_processHandle, 0) == WAIT_TIMEOUT;
	}

	int ExitCode() const override
	{
		DWORD exitCode = 0;
		if (m_processHandle != nullptr){
			::GetExitCodeProcess(m_processHandle, &exitCode);
		}

		return int(exitCode);
	}

	void Terminate() override
	{
		if (IsRunning()){
			::TerminateProcess(m_processHandle, 1);
		}
	}

	void Stop(int waitMs) override
	{
		if (m_exitNotifierPtr.IsValid()){
			m_exitNotifierPtr->setEnabled(false);
			m_exitNotifierPtr.SetPtr(nullptr);
		}

		// End of input makes the helper exit; its output pipe then breaks and the reader ends.
		CloseHandleIfValid(m_stdinWrite);
		if (m_processHandle != nullptr){
			if (::WaitForSingleObject(m_processHandle, DWORD(waitMs)) == WAIT_TIMEOUT){
				::TerminateProcess(m_processHandle, 1);
				::WaitForSingleObject(m_processHandle, 1000);
			}
			CloseHandleIfValid(m_processHandle);
		}
		if (m_readerThreadPtr.IsValid()){
			m_readerThreadPtr->wait(2000);
			m_readerThreadPtr.SetPtr(nullptr);
		}
		CloseHandleIfValid(m_stdoutRead);
	}

private:
	HANDLE m_processHandle = nullptr;
	HANDLE m_stdinWrite = nullptr;	// agent -> helper
	HANDLE m_stdoutRead = nullptr;	// helper -> agent
	istd::TDelPtr<CTerminalPtyReaderThread> m_readerThreadPtr;
	istd::TDelPtr<QWinEventNotifier> m_exitNotifierPtr;
};

#else // Q_OS_WIN


/**
	Output of a short command (loginctl), empty on failure.
*/
QByteArray RunCommand(const QString& program, const QStringList& arguments)
{
	QProcess process;
	process.setStandardErrorFile(QProcess::nullDevice());
	process.start(program, arguments, QIODevice::ReadOnly);
	if (!process.waitForFinished(3000) || process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0){
		process.kill();
		process.waitForFinished(1000);

		return QByteArray();
	}

	return process.readAllStandardOutput();
}


/**
	Properties "Key=Value" of a logind object, as \c loginctl \c show-* prints them.
*/
QMap<QByteArray, QByteArray> ParseProperties(const QByteArray& text)
{
	QMap<QByteArray, QByteArray> retVal;
	for (const QByteArray& line: text.split('\n')){
		const qsizetype separator = line.indexOf('=');
		if (separator > 0){
			retVal.insert(line.left(separator).trimmed(), line.mid(separator + 1).trimmed());
		}
	}

	return retVal;
}


/**
	The graphical session the helper shows and acts on (Linux, agent running as root).
*/
struct GraphicalSession
{
	QByteArray id;
	uid_t uid = 0;
	gid_t gid = 0;
	QByteArray userName;
	QByteArray type;		///< x11, wayland
	QByteArray sessionClass;	///< user, greeter
	QProcessEnvironment environment;
};


/**
	Variables of the display of \p session from the environment of one of its processes: the
	X authority file, the Wayland socket, the session bus.
*/
QProcessEnvironment SessionEnvironment(const GraphicalSession& session, const QByteArray& display)
{
	static const QList<QByteArray> names = {
		"DISPLAY", "XAUTHORITY", "WAYLAND_DISPLAY", "XDG_RUNTIME_DIR", "XDG_SESSION_TYPE",
		"XDG_CURRENT_DESKTOP", "DBUS_SESSION_BUS_ADDRESS", "LANG", "LANGUAGE", "LC_ALL", "LC_MESSAGES"};

	QProcessEnvironment retVal;
	QDirIterator processes(QStringLiteral("/proc"), QDir::Dirs | QDir::NoDotAndDotDot);
	while (processes.hasNext()){
		const QString directory = processes.next();
		bool isPid = false;
		processes.fileName().toInt(&isPid);
		if (!isPid){
			continue;
		}

		struct stat info{};
		if (::stat(QFile::encodeName(directory).constData(), &info) != 0 || info.st_uid != session.uid){
			continue;
		}

		QFile file(directory + QStringLiteral("/environ"));
		if (!file.open(QIODevice::ReadOnly)){
			continue;
		}
		QMap<QByteArray, QByteArray> variables;
		for (const QByteArray& entry: file.readAll().split('\0')){
			const qsizetype separator = entry.indexOf('=');
			if (separator > 0){
				variables.insert(entry.left(separator), entry.mid(separator + 1));
			}
		}
		if (variables.value("XDG_SESSION_ID") != session.id){
			continue;
		}
		const bool hasDisplay = session.type == "wayland" ? variables.contains("WAYLAND_DISPLAY") : variables.contains("DISPLAY");
		if (!hasDisplay){
			continue;
		}

		for (const QByteArray& name: names){
			if (variables.contains(name)){
				retVal.insert(QString::fromLatin1(name), QString::fromLocal8Bit(variables.value(name)));
			}
		}
		break;
	}

	// Nothing found (e.g. no process of the session has the variables yet): what logind knows.
	if (!retVal.contains(QStringLiteral("DISPLAY")) && !display.isEmpty()){
		retVal.insert(QStringLiteral("DISPLAY"), QString::fromLocal8Bit(display));
	}
	if (!retVal.contains(QStringLiteral("XDG_RUNTIME_DIR"))){
		retVal.insert(QStringLiteral("XDG_RUNTIME_DIR"), QString("/run/user/%1").arg(session.uid));
	}
	if (!retVal.contains(QStringLiteral("XDG_SESSION_TYPE"))){
		retVal.insert(QStringLiteral("XDG_SESSION_TYPE"), QString::fromLatin1(session.type));
	}

	return retVal;
}


/**
	The active session of seat0 (the screen of the computer) from logind: a user session or the
	login screen (class greeter).
*/
bool FindGraphicalSession(GraphicalSession& session, QString& description, QString& errorMessage)
{
	const QMap<QByteArray, QByteArray> seat = ParseProperties(RunCommand(QStringLiteral("loginctl"), {QStringLiteral("show-seat"), QStringLiteral("seat0")}));
	session.id = seat.value("ActiveSession");
	if (session.id.isEmpty()){
		errorMessage = QStringLiteral("No active session on the screen of this computer (logind, seat0)");

		return false;
	}

	const QMap<QByteArray, QByteArray> properties = ParseProperties(RunCommand(QStringLiteral("loginctl"), {QStringLiteral("show-session"), QString::fromLatin1(session.id)}));
	session.type = properties.value("Type");
	session.sessionClass = properties.value("Class");
	session.userName = properties.value("Name");
	bool uidValid = false;
	session.uid = uid_t(properties.value("User").toUInt(&uidValid));
	if (!uidValid || session.userName.isEmpty()){
		errorMessage = QString("The session %1 of seat0 has no user").arg(QString::fromLatin1(session.id));

		return false;
	}
	if (session.type != "x11" && session.type != "wayland"){
		errorMessage = QString("The session %1 of seat0 is not graphical (type '%2')").arg(QString::fromLatin1(session.id), QString::fromLatin1(session.type));

		return false;
	}

	const passwd* user = ::getpwuid(session.uid);
	if (user == nullptr){
		errorMessage = QString("Unknown user %1").arg(session.uid);

		return false;
	}
	session.gid = user->pw_gid;

	QProcessEnvironment environment = SessionEnvironment(session, properties.value("Display"));
	// The helper asks logind about its session (lock screen, login screen).
	environment.insert(QStringLiteral("XDG_SESSION_ID"), QString::fromLatin1(session.id));
	if (!session.sessionClass.isEmpty()){
		environment.insert(QStringLiteral("XDG_SESSION_CLASS"), QString::fromLatin1(session.sessionClass));
	}
	environment.insert(QStringLiteral("HOME"), QFile::decodeName(user->pw_dir));
	environment.insert(QStringLiteral("USER"), QString::fromLocal8Bit(session.userName));
	environment.insert(QStringLiteral("LOGNAME"), QString::fromLocal8Bit(session.userName));
	environment.insert(QStringLiteral("PATH"), QStringLiteral("/usr/local/bin:/usr/bin:/bin"));
	session.environment = environment;

	description = QString("the %1 session %2 of '%3' (%4, display '%5')")
				.arg(session.sessionClass == "greeter" ? QStringLiteral("login screen") : QStringLiteral("user"))
				.arg(QString::fromLatin1(session.id), QString::fromLocal8Bit(session.userName), QString::fromLatin1(session.type),
							environment.value(QStringLiteral("DISPLAY"), environment.value(QStringLiteral("WAYLAND_DISPLAY"))));

	return true;
}


class CPosixDesktopHostProcess: public CDesktopHostProcess
{
public:
	CPosixDesktopHostProcess()
	{
		// Xlib and the toolkits write to stderr; the protocol is on stdout only.
		m_process.setStandardErrorFile(QProcess::nullDevice());
		connect(&m_process, &QProcess::readyReadStandardOutput, this, [this](){
			Q_EMIT OutputRead(m_process.readAllStandardOutput());
		});
		connect(&m_process, &QProcess::finished, this, [this](){
			if (!m_stopping){
				Q_EMIT Exited();
			}
		});
	}

	~CPosixDesktopHostProcess() override
	{
		Stop(3000);
	}

	// reimplemented (CDesktopHostProcess)
	bool Start(const QString& program, const QStringList& arguments, QString& sessionDescription, QString& errorMessage) override
	{
		m_process.setProgram(program);
		m_process.setArguments(arguments);
		m_process.setWorkingDirectory(QFileInfo(program).absolutePath());

#if defined(Q_OS_LINUX)
		if (::geteuid() == 0){
			GraphicalSession session;
			if (!FindGraphicalSession(session, sessionDescription, errorMessage)){
				return false;
			}
			m_process.setProcessEnvironment(session.environment);

			// In the child, before exec: the user of the session, with that user's groups.
			const QByteArray userName = session.userName;
			const uid_t uid = session.uid;
			const gid_t gid = session.gid;
			m_process.setChildProcessModifier([userName, uid, gid](){
				if (::initgroups(userName.constData(), gid) != 0 || ::setgid(gid) != 0 || ::setuid(uid) != 0){
					::_exit(127);
				}
			});
		}
		else{
			sessionDescription = QStringLiteral("the session of the agent");
		}
#else
		if (::geteuid() == 0){
			errorMessage = QStringLiteral("The agent runs as root: the helper is started by the launch agent of the user session, which is not there yet");

			return false;
		}
		sessionDescription = QStringLiteral("the session of the agent");
#endif

		m_process.start(QIODevice::ReadWrite);
		if (!m_process.waitForStarted(5000)){
			errorMessage = QString("Unable to start '%1': %2").arg(program, m_process.errorString());

			return false;
		}

		return true;
	}

	bool Write(const QByteArray& data, QString& errorMessage) override
	{
		if (m_process.state() != QProcess::Running){
			errorMessage = QStringLiteral("the helper does not run");

			return false;
		}
		if (m_process.write(data) != data.size()){
			errorMessage = m_process.errorString();

			return false;
		}

		return true;
	}

	bool IsRunning() const override
	{
		return m_process.state() != QProcess::NotRunning;
	}

	int ExitCode() const override
	{
		return m_process.exitStatus() == QProcess::NormalExit ? m_process.exitCode() : -1;
	}

	void Terminate() override
	{
		if (IsRunning()){
			m_process.kill();
		}
	}

	void Stop(int waitMs) override
	{
		if (m_process.state() == QProcess::NotRunning){
			return;
		}
		m_stopping = true;
		// End of input makes the helper exit.
		m_process.closeWriteChannel();
		if (!m_process.waitForFinished(waitMs)){
			m_process.kill();
			m_process.waitForFinished(1000);
		}
	}

private:
	QProcess m_process;
	bool m_stopping = false;
};

#endif // Q_OS_WIN


} // namespace


// public static methods

CDesktopHostProcess* CDesktopHostProcess::Create()
{
#if defined(Q_OS_WIN)
	return new CWinDesktopHostProcess;
#else
	return new CPosixDesktopHostProcess;
#endif
}


bool CDesktopHostProcess::RunsAsSystem()
{
#if defined(Q_OS_WIN)
	return IsLocalSystem();
#else
	return ::geteuid() == 0;
#endif
}


} // namespace agentinodata


