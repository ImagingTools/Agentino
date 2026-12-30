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
#	include <QtCore/QDeadlineTimer>
#	include <QtCore/QJsonArray>
#	include <QtCore/QJsonDocument>
#	include <QtCore/QJsonObject>
#	include <QtCore/QPointer>
#	include <QtNetwork/QLocalServer>
#	include <QtNetwork/QLocalSocket>
#	include <cerrno>
#	include <cstring>
#	include <grp.h>
#	include <pwd.h>
#	include <signal.h>
#	include <sys/socket.h>
#	include <sys/stat.h>
#	include <sys/un.h>
#	include <unistd.h>
#	if defined(Q_OS_MACOS)
#		include <libproc.h>
#	endif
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
		// The agent running as root on macOS uses CLaunchAgentDesktopHostProcess instead.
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


/**
	Socket the waiting helpers (launch agents, macOS) connect to; the same path is in their
	launchd jobs (the plist files in Impl/AgentinoDesktopHost/Mac).
*/
const char* const LaunchAgentSocketPath = "/var/run/de.imagingtools.agentino/desktophost.sock";


/**
	User and process on the other end of a connected Unix socket.
*/
bool PeerProcess(qintptr descriptor, uid_t& uid, pid_t& pid)
{
	const int socketDescriptor = int(descriptor);
#if defined(Q_OS_MACOS)
	gid_t gid = 0;
	if (::getpeereid(socketDescriptor, &uid, &gid) != 0){
		return false;
	}
	pid_t peerPid = 0;
	socklen_t size = sizeof(peerPid);
	if (::getsockopt(socketDescriptor, SOL_LOCAL, LOCAL_PEERPID, &peerPid, &size) != 0){
		return false;
	}
	pid = peerPid;

	return true;
#elif defined(Q_OS_LINUX)
	struct ucred credentials{};
	socklen_t size = sizeof(credentials);
	if (::getsockopt(socketDescriptor, SOL_SOCKET, SO_PEERCRED, &credentials, &size) != 0){
		return false;
	}
	uid = credentials.uid;
	pid = credentials.pid;

	return true;
#else
	Q_UNUSED(socketDescriptor);
	Q_UNUSED(uid);
	Q_UNUSED(pid);

	return false;
#endif
}


/**
	Canonical path of the program a process runs, empty if unknown.
*/
QString ProcessExecutable(pid_t pid)
{
#if defined(Q_OS_MACOS)
	char path[PROC_PIDPATHINFO_MAXSIZE] = {};
	if (::proc_pidpath(pid, path, sizeof(path)) <= 0){
		return QString();
	}

	return QFileInfo(QFile::decodeName(path)).canonicalFilePath();
#elif defined(Q_OS_LINUX)
	return QFileInfo(QFile(QString("/proc/%1/exe").arg(pid)).symLinkTarget()).canonicalFilePath();
#else
	Q_UNUSED(pid);

	return QString();
#endif
}


/**
	The user at the screen of the computer: the owner of /dev/console, root at the login window.
*/
uid_t ConsoleUid()
{
	struct stat info{};

	return ::stat("/dev/console", &info) == 0 ? info.st_uid : 0;
}


QString UserName(uid_t uid)
{
	const passwd* user = ::getpwuid(uid);

	return user != nullptr ? QString::fromLocal8Bit(user->pw_name) : QString::number(uid);
}


/**
	The folder of the socket belongs to root and only root writes to it: nobody else can put a
	socket of their own in its place.
*/
bool PrepareSocketFolder(const QString& folder, QString& errorMessage)
{
	const QByteArray path = QFile::encodeName(folder);
	if (::mkdir(path.constData(), 0755) != 0 && errno != EEXIST){
		errorMessage = QString("Unable to create '%1': %2").arg(folder, QString::fromLocal8Bit(::strerror(errno)));

		return false;
	}

	struct stat info{};
	if (::lstat(path.constData(), &info) != 0 || !S_ISDIR(info.st_mode) || info.st_uid != 0 || (info.st_mode & (S_IWGRP | S_IWOTH)) != 0){
		errorMessage = QString("'%1' must be a folder of root that only root writes to").arg(folder);

		return false;
	}

	return true;
}


/**
	The helpers waiting in the graphical sessions (macOS: launchd starts one per session of a user
	and one at the login window, see Posix/LaunchAgentClient.h of AgentinoDesktopHost). A helper is
	kept only if the process on the other end runs the helper program of this agent; it says
	which session it is in, and a session of the remote desktop takes the one on the screen.

	One per agent, created on the first session, on the thread of the sessions.
*/
class CLaunchAgentHub: public QObject
{
public:
	static CLaunchAgentHub* Instance(const QString& program, QString& errorMessage)
	{
		static CLaunchAgentHub* instancePtr = nullptr;
		if (instancePtr == nullptr){
			CLaunchAgentHub* hubPtr = new CLaunchAgentHub(program);
			if (!hubPtr->Listen(errorMessage)){
				delete hubPtr;

				return nullptr;
			}
			instancePtr = hubPtr;
		}

		return instancePtr;
	}

	/**
		The helper waiting on the screen of the computer: the desktop of the user at the console,
		or the login window. Waits up to \p waitMs for it (e.g. right after the start of the agent).
		\return The connection, the caller becomes its parent; null if no helper waits there.
	*/
	QLocalSocket* TakeHelper(int waitMs, pid_t& pid, QString& description, QString& errorMessage)
	{
		const uid_t consoleUid = ConsoleUid();
		const QByteArray wantedSession = consoleUid == 0 ? QByteArrayLiteral("loginwindow") : QByteArrayLiteral("aqua");
		description = consoleUid == 0 ? QStringLiteral("the login window") : QString("the desktop of '%1'").arg(UserName(consoleUid));

		QDeadlineTimer deadline(waitMs);
		for (;;){
			for (qsizetype i = 0; i < m_helpers.size(); ++i){
				const Helper& helper = m_helpers[i];
				if (!helper.socketPtr.isNull() && helper.session == wantedSession && (consoleUid == 0 || helper.uid == consoleUid)){
					QLocalSocket* socketPtr = helper.socketPtr.data();
					pid = helper.pid;
					m_helpers.removeAt(i);
					socketPtr->disconnect(this);
					description += QString(" (launch agent, process %1)").arg(pid);

					return socketPtr;
				}
			}

			const qint64 remaining = deadline.remainingTime();
			if (remaining <= 0){
				break;
			}
			const int stepMs = int(qMin<qint64>(remaining, 200));

			// A connected helper that has not said where it is yet, otherwise a new one.
			QLocalSocket* greetingPtr = nullptr;
			for (const Helper& helper: std::as_const(m_helpers)){
				if (helper.session.isEmpty() && !helper.socketPtr.isNull()){
					greetingPtr = helper.socketPtr.data();
					break;
				}
			}
			if (greetingPtr != nullptr){
				// Its hello is handled by OnReadyRead; the list may change meanwhile.
				greetingPtr->waitForReadyRead(stepMs);
			}
			else{
				m_server.waitForNewConnection(stepMs);
			}
		}

		errorMessage = QString("no helper waits on %1: is the launch agent de.imagingtools.agentino.desktophost installed in /Library/LaunchAgents and loaded there?").arg(description);
		if (!m_lastRefusal.isEmpty()){
			errorMessage += QStringLiteral(" Last refused connection: ") + m_lastRefusal;
		}

		return nullptr;
	}

private:
	struct Helper
	{
		QPointer<QLocalSocket> socketPtr;
		QByteArray buffer;
		uid_t uid = 0;
		pid_t pid = 0;
		QByteArray session;	///< "aqua" or "loginwindow" once the helper said it.
	};

	explicit CLaunchAgentHub(const QString& program)
		:m_program(QFileInfo(program).canonicalFilePath())
	{
	}

	bool Listen(QString& errorMessage)
	{
		const QString path = QString::fromLatin1(LaunchAgentSocketPath);
		if (!PrepareSocketFolder(QFileInfo(path).absolutePath(), errorMessage)){
			return false;
		}

		// The helpers run as the users of the sessions; who is on the other end is checked.
		QLocalServer::removeServer(path);
		m_server.setSocketOptions(QLocalServer::WorldAccessOption);
		if (!m_server.listen(path)){
			errorMessage = QString("Unable to listen on '%1': %2").arg(path, m_server.errorString());

			return false;
		}
		connect(&m_server, &QLocalServer::newConnection, this, [this](){
			OnNewConnection();
		});

		return true;
	}

	void OnNewConnection()
	{
		while (QLocalSocket* socketPtr = m_server.nextPendingConnection()){
			uid_t uid = 0;
			pid_t pid = 0;
			const QString executable = PeerProcess(socketPtr->socketDescriptor(), uid, pid) ? ProcessExecutable(pid) : QString();
			if (m_program.isEmpty() || executable != m_program){
				m_lastRefusal = QString("process %1 runs '%2', not '%3'").arg(pid).arg(executable, m_program);
				socketPtr->abort();
				socketPtr->deleteLater();

				continue;
			}

			Helper helper;
			helper.socketPtr = socketPtr;
			helper.uid = uid;
			helper.pid = pid;
			m_helpers.append(helper);

			connect(socketPtr, &QLocalSocket::readyRead, this, [this, socketPtr](){
				OnReadyRead(socketPtr);
			});
			connect(socketPtr, &QLocalSocket::disconnected, this, [this, socketPtr](){
				Remove(socketPtr);
			});
		}
	}

	void OnReadyRead(QLocalSocket* socketPtr)
	{
		for (Helper& helper: m_helpers){
			if (helper.socketPtr != socketPtr){
				continue;
			}

			helper.buffer += socketPtr->readAll();
			if (!helper.session.isEmpty()){
				// Nothing else comes before the start of a session.
				helper.buffer.clear();

				return;
			}
			const qsizetype end = helper.buffer.indexOf('\n');
			if (end < 0){
				if (helper.buffer.size() > 64 * 1024){
					m_lastRefusal = QString("process %1 sent no hello").arg(helper.pid);
					Remove(socketPtr);
				}

				return;
			}

			const QJsonObject hello = QJsonDocument::fromJson(helper.buffer.left(end)).object();
			helper.buffer.clear();
			const QByteArray session = hello.value(QStringLiteral("session")).toString().toLatin1();
			const bool valid = hello.value(QStringLiteral("t")).toString() == QStringLiteral("hello")
						&& hello.value(QStringLiteral("version")).toInt() == 1
						&& hello.value(QStringLiteral("pid")).toVariant().toLongLong() == qlonglong(helper.pid)
						&& hello.value(QStringLiteral("uid")).toVariant().toLongLong() == qlonglong(helper.uid)
						&& (session == "aqua" || session == "loginwindow");
			if (!valid){
				m_lastRefusal = QString("process %1 sent a hello that does not fit: %2").arg(helper.pid).arg(QString::fromUtf8(QJsonDocument(hello).toJson(QJsonDocument::Compact)));
				Remove(socketPtr);

				return;
			}
			helper.session = session;

			return;
		}
	}

	void Remove(QLocalSocket* socketPtr)
	{
		for (qsizetype i = 0; i < m_helpers.size(); ++i){
			if (m_helpers[i].socketPtr == socketPtr){
				m_helpers.removeAt(i);
				break;
			}
		}
		socketPtr->disconnect(this);
		socketPtr->abort();
		socketPtr->deleteLater();
	}

	QString m_program;
	QLocalServer m_server;
	QList<Helper> m_helpers;
	QString m_lastRefusal;
};


/**
	The helper on macOS when the agent runs as root (LaunchDaemon): a helper waiting in the session
	on the screen takes the session; its connection is its standard input and output.
*/
class CLaunchAgentDesktopHostProcess: public CDesktopHostProcess
{
public:
	~CLaunchAgentDesktopHostProcess() override
	{
		Stop(3000);
	}

	// reimplemented (CDesktopHostProcess)
	bool Start(const QString& program, const QStringList& arguments, QString& sessionDescription, QString& errorMessage) override
	{
		CLaunchAgentHub* hubPtr = CLaunchAgentHub::Instance(program, errorMessage);
		if (hubPtr == nullptr){
			return false;
		}

		QLocalSocket* socketPtr = hubPtr->TakeHelper(5000, m_pid, sessionDescription, errorMessage);
		if (socketPtr == nullptr){
			return false;
		}
		socketPtr->setParent(this);
		m_socketPtr = socketPtr;
		connect(socketPtr, &QLocalSocket::readyRead, this, [this](){
			if (!m_socketPtr.isNull()){
				Q_EMIT OutputRead(m_socketPtr->readAll());
			}
		});
		connect(socketPtr, &QLocalSocket::disconnected, this, [this](){
			if (!m_stopping){
				Q_EMIT Exited();
			}
		});

		QJsonArray argumentList;
		for (const QString& argument: arguments){
			argumentList.append(argument);
		}
		const QJsonObject start{{QStringLiteral("t"), QStringLiteral("start")}, {QStringLiteral("args"), argumentList}};

		return Write(QJsonDocument(start).toJson(QJsonDocument::Compact) + '\n', errorMessage);
	}

	bool Write(const QByteArray& data, QString& errorMessage) override
	{
		if (!IsRunning()){
			errorMessage = QStringLiteral("the helper does not run");

			return false;
		}
		if (m_socketPtr->write(data) != data.size()){
			errorMessage = m_socketPtr->errorString();

			return false;
		}
		m_socketPtr->flush();

		return true;
	}

	bool IsRunning() const override
	{
		return !m_socketPtr.isNull() && m_socketPtr->state() != QLocalSocket::UnconnectedState;
	}

	int ExitCode() const override
	{
		return m_killed ? -1 : 0;
	}

	void Terminate() override
	{
		if (IsRunning()){
			Kill();
			m_socketPtr->abort();
		}
	}

	void Stop(int waitMs) override
	{
		if (!IsRunning()){
			return;
		}
		m_stopping = true;
		m_socketPtr->flush();
		// End of input makes the helper exit; its last lines still come.
		::shutdown(int(m_socketPtr->socketDescriptor()), SHUT_WR);
		if (!m_socketPtr->waitForDisconnected(waitMs)){
			Kill();
			m_socketPtr->abort();
		}
	}

private:
	void Kill()
	{
		if (m_pid > 0){
			::kill(m_pid, SIGKILL);
			m_killed = true;
		}
	}

	QPointer<QLocalSocket> m_socketPtr;
	pid_t m_pid = 0;
	bool m_stopping = false;
	bool m_killed = false;
};

#endif // Q_OS_WIN


} // namespace


// public static methods

CDesktopHostProcess* CDesktopHostProcess::Create()
{
#if defined(Q_OS_WIN)
	return new CWinDesktopHostProcess;
#elif defined(Q_OS_MACOS)
	// A LaunchDaemon cannot start a process in the graphical session of a user: launchd keeps the
	// helper waiting there.
	if (::geteuid() == 0){
		return new CLaunchAgentDesktopHostProcess;
	}

	return new CPosixDesktopHostProcess;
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


