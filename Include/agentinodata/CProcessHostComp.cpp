// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#include <agentinodata/CProcessHostComp.h>


// Qt includes
#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QMetaObject>
#include <QtCore/QSet>
#include <QtCore/QThread>
#include <QtCore/QVector>

#ifdef Q_OS_WIN
#	ifndef WIN32_LEAN_AND_MEAN
#		define WIN32_LEAN_AND_MEAN
#	endif
#	include <windows.h>
#	include <tlhelp32.h>
#	include <restartmanager.h>
#	include <string>
#	include <vector>
#	ifdef _MSC_VER
#		pragma comment(lib, "Rstrtmgr.lib")
#		pragma comment(lib, "Advapi32.lib")
#	endif
#else
#	include <errno.h>
#	include <signal.h>
#	include <unistd.h>
#	ifdef Q_OS_MACOS
#		include <libproc.h>
#	endif
#endif


namespace agentinodata
{


namespace
{


void CloseNativeHandle(void*& handle)
{
#ifdef Q_OS_WIN
	if (handle != nullptr){
		::CloseHandle(static_cast<HANDLE>(handle));
		handle = nullptr;
	}
#else
	Q_UNUSED(handle);
	handle = nullptr;
#endif
}


#ifdef Q_OS_WIN
/**
	The user of a process: \a tokenUser gets the TOKEN_USER of its token.
*/
bool ReadProcessUser(HANDLE processHandle, std::vector<BYTE>& tokenUser)
{
	HANDLE tokenHandle = nullptr;
	if (!::OpenProcessToken(processHandle, TOKEN_QUERY, &tokenHandle)){
		return false;
	}

	DWORD size = 0;
	::GetTokenInformation(tokenHandle, TokenUser, nullptr, 0, &size);
	if (size == 0){
		::CloseHandle(tokenHandle);
		return false;
	}

	tokenUser.assign(size, 0);
	const BOOL ok = ::GetTokenInformation(tokenHandle, TokenUser, tokenUser.data(), size, &size);
	::CloseHandle(tokenHandle);

	return ok != FALSE;
}


// The UNICODE_STRING of ntdll (winternl.h is not included).
struct NativeUnicodeString
{
	USHORT Length;
	USHORT MaximumLength;
	PWSTR Buffer;
};

typedef LONG (NTAPI *NtQueryInformationProcessFunction)(HANDLE, ULONG, PVOID, ULONG, PULONG);

// PROCESSINFOCLASS::ProcessCommandLineInformation (Windows 8.1 and later)
const ULONG s_processCommandLineInformation = 60;


/**
	The command line of a process (NtQueryInformationProcess, as the Task Manager shows it).
*/
bool ReadProcessCommandLine(qint64 pid, QString& commandLine, QString& errorMessage)
{
	commandLine.clear();

	HMODULE ntdllHandle = ::GetModuleHandleW(L"ntdll.dll");
	const NtQueryInformationProcessFunction queryFunction = ntdllHandle != nullptr
				? reinterpret_cast<NtQueryInformationProcessFunction>(::GetProcAddress(ntdllHandle, "NtQueryInformationProcess"))
				: nullptr;
	if (queryFunction == nullptr){
		errorMessage = QStringLiteral("NtQueryInformationProcess is not available");
		return false;
	}

	HANDLE processHandle = ::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, static_cast<DWORD>(pid));
	if (processHandle == nullptr || processHandle == INVALID_HANDLE_VALUE){
		errorMessage = QStringLiteral("OpenProcess(query) failed for pid %1 (err %2)").arg(pid).arg(static_cast<qulonglong>(::GetLastError()));
		return false;
	}

	// The first call gives the size of the buffer.
	ULONG size = 0;
	queryFunction(processHandle, s_processCommandLineInformation, nullptr, 0, &size);
	if (size < sizeof(NativeUnicodeString)){
		size = sizeof(NativeUnicodeString) + 32768 * sizeof(wchar_t);
	}

	std::vector<BYTE> buffer(size, 0);
	const LONG status = queryFunction(processHandle, s_processCommandLineInformation, buffer.data(), size, &size);
	::CloseHandle(processHandle);

	if (status < 0){
		errorMessage = QStringLiteral("Unable to read the command line of process %1 (status 0x%2)")
					.arg(pid)
					.arg(static_cast<qulonglong>(static_cast<ULONG>(status)), 8, 16, QLatin1Char('0'));
		return false;
	}

	// The string is in the buffer, after the UNICODE_STRING pointing to it.
	const NativeUnicodeString* stringPtr = reinterpret_cast<const NativeUnicodeString*>(buffer.data());
	if (stringPtr->Buffer != nullptr && stringPtr->Length > 0){
		commandLine = QString::fromWCharArray(stringPtr->Buffer, static_cast<int>(stringPtr->Length / sizeof(wchar_t)));
	}

	return true;
}
#endif


} // namespace


// public methods

bool CProcessHostComp::Spawn(const SpawnRequest& request, qint64& pid, QString& errorMessage)
{
	// QProcess must be created/parented on this component's thread (main). Callers from
	// GQL workers must hop here first (CServiceSupervisorComp::StartService does).
	if (QThread::currentThread() != thread()){
		bool ok = false;
		qint64 localPid = 0;
		QString localError;
		const bool invoked = QMetaObject::invokeMethod(
					this,
					[this, request, &ok, &localPid, &localError]() {
						ok = Spawn(request, localPid, localError);
					},
					Qt::BlockingQueuedConnection);
		pid = localPid;
		errorMessage = localError;
		if (!invoked){
			errorMessage = QStringLiteral("Unable to invoke Spawn on ProcessHost thread");
			return false;
		}
		return ok;
	}

	pid = 0;
	if (request.serviceId.isEmpty() || request.program.isEmpty()){
		errorMessage = QStringLiteral("Invalid spawn request");
		return false;
	}

	if (m_children.contains(request.serviceId)){
		Child& existing = m_children[request.serviceId];
		if (ChildIsAlive(existing)){
			errorMessage = QStringLiteral("Service already has a running child");
			return false;
		}
		ClearChildEntry(request.serviceId, false);
	}

	QProcess* process = new QProcess(this);
	process->setProperty("serviceId", request.serviceId);
	if (!request.workingDirectory.isEmpty()){
		process->setWorkingDirectory(request.workingDirectory);
	}

	connect(process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
			this, &CProcessHostComp::OnProcessFinished);
	connect(process, &QProcess::errorOccurred, this, &CProcessHostComp::OnProcessError);
	connect(process, &QProcess::started, this, &CProcessHostComp::OnProcessStarted);

	// Insert before start/waitForStarted: started() is emitted synchronously inside
	// waitForStarted, and OnProcessStarted must find the service in m_children to
	// emit ChildStarted (supervisor Starting → Running).
	Child child;
	child.process = process;
	child.pid = 0;
	child.adopted = false;
	m_children.insert(request.serviceId, child);

#ifndef Q_OS_WIN
	// Make the spawned process its own session/process-group leader, so a start
	// script or service that forks a background worker without detaching itself
	// stays in the same group and can be killed together with it later.
	process->setChildProcessModifier([](){
		::setsid();
	});
#endif

	process->start(request.program, request.arguments);
	if (!process->waitForStarted(5000)){
		errorMessage = process->errorString();
		m_children.remove(request.serviceId);
		process->disconnect(this);
		process->deleteLater();
		return false;
	}

	const qint64 startedPid = process->processId();
	m_children[request.serviceId].pid = startedPid;
	pid = startedPid;
	return true;
}


bool CProcessHostComp::TryAdopt(const AdoptRequest& request, QString& errorMessage)
{
	if (request.serviceId.isEmpty() || request.pid <= 0){
		errorMessage = QStringLiteral("Invalid adopt request");
		return false;
	}

	if (m_children.contains(request.serviceId) && ChildIsAlive(m_children[request.serviceId])){
		if (m_children[request.serviceId].pid == request.pid){
			return true; // already tracking
		}
		errorMessage = QStringLiteral("Service already has a different running child");
		return false;
	}

	if (m_children.contains(request.serviceId)){
		ClearChildEntry(request.serviceId, false);
	}

	if (!IsPidAlive(request.pid)){
		errorMessage = QStringLiteral("Process %1 is not running").arg(request.pid);
		return false;
	}

	if (!request.expectedProgram.isEmpty()){
		QString imagePath;
		QString pathError;
		if (!QueryProcessImagePath(request.pid, imagePath, pathError)){
			errorMessage = pathError.isEmpty()
						? QStringLiteral("Unable to query image path for pid %1").arg(request.pid)
						: pathError;
			return false;
		}
		if (!ImagePathMatches(imagePath, request.expectedProgram)){
			errorMessage = QStringLiteral("PID %1 image '%2' does not match expected '%3'")
						.arg(request.pid)
						.arg(imagePath, request.expectedProgram);
			return false;
		}
	}

	Child child;
	child.pid = request.pid;
	child.adopted = true;
	child.process = nullptr;

#ifdef Q_OS_WIN
	HANDLE handle = ::OpenProcess(
				PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_TERMINATE | SYNCHRONIZE,
				FALSE,
				static_cast<DWORD>(request.pid));
	if (handle == nullptr || handle == INVALID_HANDLE_VALUE){
		errorMessage = QStringLiteral("OpenProcess failed for pid %1 (err %2)")
					.arg(request.pid)
					.arg(static_cast<qulonglong>(::GetLastError()));
		return false;
	}
	child.nativeHandle = handle;
#endif

	m_children.insert(request.serviceId, child);
	EnsureAdoptPollTimer();
	// Do not emit ChildStarted here — caller (supervisor) drives FSM
	// Stopped/Crashed → Starting → Running after a successful adopt.
	return true;
}


bool CProcessHostComp::SignalStop(const QByteArray& serviceId, QString& errorMessage)
{
	if (QThread::currentThread() != thread()){
		bool ok = false;
		QString localError;
		const bool invoked = QMetaObject::invokeMethod(
					this,
					[this, serviceId, &ok, &localError]() {
						ok = SignalStop(serviceId, localError);
					},
					Qt::BlockingQueuedConnection);
		errorMessage = localError;
		return invoked && ok;
	}

	if (!m_children.contains(serviceId)){
		errorMessage = QStringLiteral("No child process for service");
		return false;
	}
	Child& child = m_children[serviceId];
	if (child.adopted){
		child.stopRequested = true;
		return TerminateOsProcess(child, false, errorMessage);
	}
	if (child.process == nullptr){
		errorMessage = QStringLiteral("No child process for service");
		return false;
	}
	return TerminateSpawnedProcess(child, false, errorMessage);
}


bool CProcessHostComp::ForceKill(const QByteArray& serviceId, QString& errorMessage)
{
	if (QThread::currentThread() != thread()){
		bool ok = false;
		QString localError;
		const bool invoked = QMetaObject::invokeMethod(
					this,
					[this, serviceId, &ok, &localError]() {
						ok = ForceKill(serviceId, localError);
					},
					Qt::BlockingQueuedConnection);
		errorMessage = localError;
		return invoked && ok;
	}

	if (!m_children.contains(serviceId)){
		errorMessage = QStringLiteral("No child process for service");
		return false;
	}
	Child& child = m_children[serviceId];
	if (child.adopted){
		child.stopRequested = true;
		return TerminateOsProcess(child, true, errorMessage);
	}
	if (child.process == nullptr){
		errorMessage = QStringLiteral("No child process for service");
		return false;
	}
	return TerminateSpawnedProcess(child, true, errorMessage);
}


bool CProcessHostComp::IsRunning(const QByteArray& serviceId) const
{
	if (!m_children.contains(serviceId)){
		return false;
	}
	return ChildIsAlive(m_children[serviceId]);
}


qint64 CProcessHostComp::Pid(const QByteArray& serviceId) const
{
	if (!m_children.contains(serviceId)){
		return 0;
	}
	return m_children[serviceId].pid;
}


QList<qint64> CProcessHostComp::FindUntrackedProcesses(const QString& program) const
{
	QList<qint64> pids;

	const QString expectedPath = QFileInfo(program).canonicalFilePath();
	if (expectedPath.isEmpty()){
		return pids;
	}

	// The processes of the host and the agent itself are not looked at.
	QSet<qint64> knownPids;
	knownPids.insert(QCoreApplication::applicationPid());
	for (auto it = m_children.constBegin(); it != m_children.constEnd(); ++it){
		if (it->pid > 0){
			knownPids.insert(it->pid);
		}
	}

#ifdef Q_OS_LINUX
	const Qt::CaseSensitivity pathCase = Qt::CaseSensitive;
#else
	const Qt::CaseSensitivity pathCase = Qt::CaseInsensitive;
#endif

	const QList<qint64> processIds = ListProcessIds();
	for (const qint64 pid : processIds){
		// An ended process may still be listed (its handles are open).
		if (pid <= 0 || knownPids.contains(pid) || !IsPidAlive(pid)){
			continue;
		}

		// A process the agent may not open is not looked at.
		QString imagePath;
		QString errorMessage;
		if (!QueryProcessImagePath(pid, imagePath, errorMessage)){
			continue;
		}

		const QString actualPath = QFileInfo(QDir::fromNativeSeparators(imagePath)).canonicalFilePath();
		if (!actualPath.isEmpty() && actualPath.compare(expectedPath, pathCase) == 0){
			pids << pid;
		}
	}

	return pids;
}


QHash<QString, QList<qint64>> CProcessHostComp::FindFileUsers(const QStringList& filePaths) const
{
	QHash<QString, QList<qint64>> users;
	if (filePaths.isEmpty()){
		return users;
	}

#if defined(Q_OS_WIN)
	// One session for all the files first: usually none of them is used.
	if (FindProcessesUsingFiles(filePaths).isEmpty()){
		return users;
	}

	for (const QString& filePath : filePaths){
		const QList<qint64> pids = FindProcessesUsingFiles(QStringList() << filePath);
		if (!pids.isEmpty()){
			users.insert(filePath, pids);
		}
	}
#elif defined(Q_OS_LINUX)
	// The paths as given by their canonical paths: /proc shows the real paths.
	QHash<QString, QString> filePathsByCanonical;
	for (const QString& filePath : filePaths){
		const QString canonicalPath = QFileInfo(filePath).canonicalFilePath();
		if (!canonicalPath.isEmpty()){
			filePathsByCanonical.insert(canonicalPath, filePath);
		}
	}

	if (filePathsByCanonical.isEmpty()){
		return users;
	}

	const QList<qint64> processIds = ListProcessIds();
	for (const qint64 pid : processIds){
		const QString processFolder = QStringLiteral("/proc/%1").arg(pid);
		QSet<QString> usedPaths;

		// The executable and the opened files (the processes of the other users are not readable: skipped).
		QStringList linkPaths;
		linkPaths << processFolder + QStringLiteral("/exe");
		const QString fdFolder = processFolder + QStringLiteral("/fd");
		const QStringList descriptors = QDir(fdFolder).entryList(QDir::AllEntries | QDir::System | QDir::NoDotAndDotDot);
		for (const QString& descriptor : descriptors){
			linkPaths << fdFolder + QLatin1Char('/') + descriptor;
		}

		for (const QString& linkPath : linkPaths){
			const QString target = QFile::symLinkTarget(linkPath);
			if (!target.isEmpty() && filePathsByCanonical.contains(target)){
				usedPaths.insert(target);
			}
		}

		// The loaded libraries and the mapped files: the path is the last column of a line.
		QFile mapsFile(processFolder + QStringLiteral("/maps"));
		if (mapsFile.open(QIODevice::ReadOnly)){
			while (!mapsFile.atEnd()){
				const QByteArray line = mapsFile.readLine();
				const int pathIndex = line.indexOf('/');
				if (pathIndex < 0){
					continue;
				}

				const QString mappedPath = QString::fromUtf8(line.mid(pathIndex)).trimmed();
				if (filePathsByCanonical.contains(mappedPath)){
					usedPaths.insert(mappedPath);
				}
			}
		}

		for (const QString& usedPath : usedPaths){
			users[filePathsByCanonical.value(usedPath)] << pid;
		}
	}
#endif

	return users;
}


bool CProcessHostComp::EndUntrackedProcess(qint64 pid, bool force, QString& errorMessage)
{
	if (pid <= 0 || pid == QCoreApplication::applicationPid()){
		errorMessage = QStringLiteral("Invalid pid %1").arg(pid);
		return false;
	}

	for (auto it = m_children.constBegin(); it != m_children.constEnd(); ++it){
		if (it->pid == pid){
			errorMessage = QStringLiteral("Process %1 is supervised by the agent").arg(pid);
			return false;
		}
	}

#ifdef Q_OS_WIN
	Q_UNUSED(force);

	HANDLE handle = ::OpenProcess(PROCESS_TERMINATE, FALSE, static_cast<DWORD>(pid));
	if (handle == nullptr || handle == INVALID_HANDLE_VALUE){
		const DWORD openError = ::GetLastError();
		if (!IsPidAlive(pid)){
			return true;
		}
		errorMessage = QStringLiteral("Unable to open process %1 for terminate (err %2)").arg(pid).arg(static_cast<qulonglong>(openError));
		return false;
	}

	const BOOL ok = ::TerminateProcess(handle, 1);
	const DWORD terminateError = ::GetLastError();
	::CloseHandle(handle);
	if (!ok && IsPidAlive(pid)){
		errorMessage = QStringLiteral("TerminateProcess failed for pid %1 (err %2)").arg(pid).arg(static_cast<qulonglong>(terminateError));
		return false;
	}
	return true;
#else
	if (::kill(static_cast<pid_t>(pid), force ? SIGKILL : SIGTERM) != 0 && errno != ESRCH){
		errorMessage = QStringLiteral("kill(%1) failed: %2").arg(pid).arg(errno);
		return false;
	}
	return true;
#endif
}


QString CProcessHostComp::GetProcessPath(qint64 pid) const
{
	QString imagePath;
	QString errorMessage;
	if (!QueryProcessImagePath(pid, imagePath, errorMessage)){
		return QString();
	}

	return imagePath;
}


bool CProcessHostComp::GetProcessCommand(qint64 pid, ProcessCommand& command, QString& errorMessage) const
{
	command = ProcessCommand();
	command.pid = pid;

	if (pid <= 0 || pid == QCoreApplication::applicationPid()){
		errorMessage = QStringLiteral("Invalid pid %1").arg(pid);
		return false;
	}

	// The program of another user is not started by the agent under its own account.
	if (!IsProcessOfAgentUser(pid, errorMessage)){
		return false;
	}

	if (!QueryProcessImagePath(pid, command.program, errorMessage)){
		return false;
	}

	if (!QueryProcessArguments(pid, command.arguments, command.nativeArguments, command.workingDirectory, errorMessage)){
		return false;
	}

	if (command.workingDirectory.isEmpty()){
		command.workingDirectory = QFileInfo(command.program).absolutePath();
	}

	return true;
}


bool CProcessHostComp::StartProcess(const ProcessCommand& command, qint64& pid, QString& errorMessage)
{
	pid = 0;

	if (command.program.isEmpty()){
		errorMessage = QStringLiteral("No program to start");
		return false;
	}

	QProcess process;
	process.setProgram(command.program);
	process.setArguments(command.arguments);
#ifdef Q_OS_WIN
	// The command line after the program as it was: its quoting is kept.
	if (!command.nativeArguments.isEmpty()){
		process.setNativeArguments(command.nativeArguments);
	}
#endif
	if (!command.workingDirectory.isEmpty() && QFileInfo(command.workingDirectory).isDir()){
		process.setWorkingDirectory(command.workingDirectory);
	}

	if (!process.startDetached(&pid)){
		errorMessage = process.errorString();
		return false;
	}

	return true;
}


void CProcessHostComp::Release(const QByteArray& serviceId)
{
	// Do not kill adopted processes on release (may re-bind after agent restart).
	// Spawned QProcess children are agent-owned and are killed if still running.
	ClearChildEntry(serviceId, /*killSpawnedIfRunning=*/true);
}


// protected methods

void CProcessHostComp::OnComponentCreated()
{
	BaseClass::OnComponentCreated();
	if (m_adoptPollMsAttrPtr.IsValid() && *m_adoptPollMsAttrPtr > 0){
		m_adoptPollMs = *m_adoptPollMsAttrPtr;
	}
}


void CProcessHostComp::OnComponentDestroyed()
{
	if (m_adoptPollTimer != nullptr){
		m_adoptPollTimer->stop();
	}
	const QList<QByteArray> ids = m_children.keys();
	for (const QByteArray& id : ids) {
		// Agent shutdown: leave adopted OS processes alone (durable PID can re-adopt).
		// Kill only QProcess-spawned children that are still running.
		ClearChildEntry(id, /*killSpawnedIfRunning=*/true);
	}
	BaseClass::OnComponentDestroyed();
}


// private slots

void CProcessHostComp::OnProcessFinished(int exitCode, QProcess::ExitStatus exitStatus)
{
	const QByteArray serviceId = ServiceIdForSender();
	if (serviceId.isEmpty()){
		return;
	}
	if (!m_children.contains(serviceId)){
		return;
	}
	const bool stopRequested = m_children.value(serviceId).stopRequested;
	if (stopRequested){
		exitStatus = QProcess::NormalExit;
	}
	ClearChildEntry(serviceId, false);
	emit ChildExited(serviceId, exitCode, exitStatus);
}


void CProcessHostComp::OnProcessError(QProcess::ProcessError error)
{
	const QByteArray serviceId = ServiceIdForSender();
	if (serviceId.isEmpty() || !m_children.contains(serviceId)){
		return;
	}
	if (error == QProcess::Crashed
				&& m_children.contains(serviceId)
				&& m_children[serviceId].stopRequested) {
		return;
	}
	QProcess* process = qobject_cast<QProcess*>(sender());
	const QString message = process != nullptr ? process->errorString() : QStringLiteral("Process error");
	emit ChildError(serviceId, message);
}


void CProcessHostComp::OnProcessStarted()
{
	const QByteArray serviceId = ServiceIdForSender();
	if (serviceId.isEmpty()){
		return;
	}
	QProcess* process = qobject_cast<QProcess*>(sender());
	if (process != nullptr && m_children.contains(serviceId)){
		m_children[serviceId].pid = process->processId();
		emit ChildStarted(serviceId, m_children[serviceId].pid);
	}
}


void CProcessHostComp::OnAdoptPoll()
{
	QList<QByteArray> dead;
	for (auto it = m_children.constBegin(); it != m_children.constEnd(); ++it) {
		if (it->adopted && !ChildIsAlive(*it)){
			dead.append(it.key());
		}
	}
	for (const QByteArray& serviceId : dead) {
		const bool stopRequested = m_children.value(serviceId).stopRequested;
		ClearChildEntry(serviceId, false);
		emit ChildExited(
				serviceId,
				-1,
				stopRequested ? QProcess::NormalExit : QProcess::CrashExit);
	}
	// Stop poll when nothing adopted remains.
	bool anyAdopted = false;
	for (auto it = m_children.constBegin(); it != m_children.constEnd(); ++it) {
		if (it->adopted){
			anyAdopted = true;
			break;
		}
	}
	if (!anyAdopted && m_adoptPollTimer != nullptr){
		m_adoptPollTimer->stop();
	}
}


// private methods

QByteArray CProcessHostComp::ServiceIdForSender() const
{
	QProcess* process = qobject_cast<QProcess*>(sender());
	if (process == nullptr){
		return {};
	}
	return process->property("serviceId").toByteArray();
}


void CProcessHostComp::EnsureAdoptPollTimer()
{
	if (m_adoptPollTimer == nullptr){
		m_adoptPollTimer = new QTimer(this);
		connect(m_adoptPollTimer, &QTimer::timeout, this, &CProcessHostComp::OnAdoptPoll);
	}
	if (!m_adoptPollTimer->isActive()){
		m_adoptPollTimer->start(qMax(200, m_adoptPollMs));
	}
}


void CProcessHostComp::ClearChildEntry(const QByteArray& serviceId, bool killSpawnedIfRunning)
{
	if (!m_children.contains(serviceId)){
		return;
	}
	Child child = m_children.take(serviceId);
	if (child.process != nullptr){
		child.process->disconnect(this);
		if (killSpawnedIfRunning && child.process->state() != QProcess::NotRunning){
#ifdef Q_OS_WIN
			child.process->kill();
#else
			if (child.pid > 0){
				// Kill the whole process group: see TerminateSpawnedProcess.
				::kill(static_cast<pid_t>(-child.pid), SIGKILL);
			}
			else {
				// PID not recorded yet (race with Spawn() still starting) - kill(0, ...)
				// would hit our own process group, so signal just this process instead.
				child.process->kill();
			}
#endif
			child.process->waitForFinished(1000);
		}
		child.process->deleteLater();
	}
	CloseNativeHandle(child.nativeHandle);
}


bool CProcessHostComp::ChildIsAlive(const Child& child) const
{
	if (child.adopted){
		return child.pid > 0 && IsPidAlive(child.pid);
	}
	if (child.process == nullptr){
		return false;
	}
	return child.process->state() != QProcess::NotRunning;
}


bool CProcessHostComp::TerminateSpawnedProcess(Child& child, bool force, QString& errorMessage) const
{
	if (child.process == nullptr){
		errorMessage = QStringLiteral("No child process for service");
		return false;
	}
	if (child.process->state() == QProcess::NotRunning){
		return true;
	}
	child.stopRequested = true;
#ifdef Q_OS_WIN
	if (force){
		child.process->kill();
	}
	else {
		// Give cooperative services a short exit window before the guaranteed kill fallback.
		child.process->terminate();
	}
	if (!child.process->waitForFinished(force ? 2000 : 500)){
		if (force){
			errorMessage = QStringLiteral("Process %1 did not stop after kill").arg(child.pid);
			return false;
		}
		child.process->kill();
		if (!child.process->waitForFinished(2000)){
			errorMessage = QStringLiteral("Process %1 did not stop after terminate and kill").arg(child.pid);
			return false;
		}
	}
	return true;
#else
	// Signal the whole process group, not just the tracked pid: the process was
	// started as its own session/group leader (setsid in Spawn's child-process
	// modifier), so a start script or service that forks a background worker
	// without detaching itself is still in the same group and dies with it.
	// child.pid can still be 0 here if this races with Spawn() before the pid is
	// recorded - kill(0, ...) would hit our own process group, so fall back to
	// signalling just this process in that case.
	if (child.pid > 0){
		const pid_t groupId = static_cast<pid_t>(-child.pid);
		if (::kill(groupId, force ? SIGKILL : SIGTERM) != 0 && errno != ESRCH){
			errorMessage = QStringLiteral("kill(%1) failed: %2").arg(groupId).arg(errno);
			return false;
		}
	}
	else if (force){
		child.process->kill();
	}
	else {
		child.process->terminate();
	}
	if (!child.process->waitForFinished(force ? 2000 : 500)){
		if (force){
			errorMessage = QStringLiteral("Process %1 did not stop after kill").arg(child.pid);
			return false;
		}
		if (child.pid > 0){
			::kill(static_cast<pid_t>(-child.pid), SIGKILL);
		}
		else {
			child.process->kill();
		}
		if (!child.process->waitForFinished(2000)){
			errorMessage = QStringLiteral("Process %1 did not stop after terminate and kill").arg(child.pid);
			return false;
		}
	}
	return true;
#endif
}


bool CProcessHostComp::TerminateOsProcess(const Child& child, bool force, QString& errorMessage) const
{
	if (child.pid <= 0){
		errorMessage = QStringLiteral("No pid for adopted child");
		return false;
	}
#ifdef Q_OS_WIN
	HANDLE handle = static_cast<HANDLE>(child.nativeHandle);
	HANDLE opened = nullptr;
	if (handle == nullptr){
		opened = ::OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, static_cast<DWORD>(child.pid));
		handle = opened;
	}
	if (handle == nullptr || handle == INVALID_HANDLE_VALUE){
		errorMessage = QStringLiteral("Unable to open process %1 for terminate").arg(child.pid);
		return false;
	}
	// Graceful terminate is not reliable for arbitrary GUI/service processes without
	// a custom protocol; ForceKill and SignalStop both end the process by PID.
	Q_UNUSED(force);
	const BOOL ok = ::TerminateProcess(handle, 1);
	if (!ok){
		if (opened != nullptr){
			::CloseHandle(opened);
		}
		errorMessage = QStringLiteral("TerminateProcess failed for pid %1").arg(child.pid);
		return false;
	}
	const bool stopped = !force || ::WaitForSingleObject(handle, 2000) == WAIT_OBJECT_0;
	if (opened != nullptr){
		::CloseHandle(opened);
	}
	if (!stopped){
		errorMessage = QStringLiteral("Process %1 did not stop after TerminateProcess").arg(child.pid);
		return false;
	}
	return true;
#else
	const int sig = force ? SIGKILL : SIGTERM;
	const pid_t targetPid = static_cast<pid_t>(child.pid);
	// Only signal the whole process group when the pid is actually its own group's
	// leader (true for durable PIDs recorded from processes we spawned, which are
	// made session leaders via setsid()); otherwise fall back to signalling just the
	// pid so an unrelated process group is never touched.
	const pid_t groupId = ::getpgid(targetPid);
	const pid_t killTarget = (groupId != -1 && groupId == targetPid) ? -targetPid : targetPid;
	if (::kill(killTarget, sig) != 0){
		if (errno == ESRCH){
			return true;
		}
		errorMessage = QStringLiteral("kill(%1) failed: %2").arg(child.pid).arg(errno);
		return false;
	}
	if (force){
		for (int attempt = 0; attempt < 40 && IsPidAlive(child.pid); ++attempt) {
			QThread::msleep(50);
		}
		if (IsPidAlive(child.pid)){
			errorMessage = QStringLiteral("Process %1 did not stop after SIGKILL").arg(child.pid);
			return false;
		}
	}
	return true;
#endif
}


bool CProcessHostComp::IsPidAlive(qint64 pid)
{
	if (pid <= 0){
		return false;
	}
#ifdef Q_OS_WIN
	HANDLE handle = ::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, static_cast<DWORD>(pid));
	if (handle == nullptr || handle == INVALID_HANDLE_VALUE){
		return false;
	}
	DWORD exitCode = 0;
	const BOOL ok = ::GetExitCodeProcess(handle, &exitCode);
	::CloseHandle(handle);
	return ok && exitCode == STILL_ACTIVE;
#else
	return ::kill(static_cast<pid_t>(pid), 0) == 0 || errno == EPERM;
#endif
}


QList<qint64> CProcessHostComp::ListProcessIds()
{
	QList<qint64> pids;

#if defined(Q_OS_WIN)
	HANDLE snapshot = ::CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
	if (snapshot == INVALID_HANDLE_VALUE){
		return pids;
	}

	PROCESSENTRY32W entry;
	entry.dwSize = sizeof(entry);
	if (::Process32FirstW(snapshot, &entry)){
		do{
			pids << static_cast<qint64>(entry.th32ProcessID);
		} while (::Process32NextW(snapshot, &entry));
	}

	::CloseHandle(snapshot);
#elif defined(Q_OS_MACOS)
	const int count = ::proc_listallpids(nullptr, 0);
	if (count <= 0){
		return pids;
	}

	// Room for the processes started meanwhile.
	QVector<pid_t> buffer(count + 64);
	const int listed = ::proc_listallpids(buffer.data(), int(buffer.size() * sizeof(pid_t)));
	for (int index = 0; index < listed && index < buffer.size(); ++index){
		pids << static_cast<qint64>(buffer[index]);
	}
#else
	const QStringList entries = QDir(QStringLiteral("/proc")).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
	pids.reserve(entries.size());
	for (const QString& entry : entries){
		bool isNumber = false;
		const qint64 pid = entry.toLongLong(&isNumber);
		if (isNumber){
			pids << pid;
		}
	}
#endif

	return pids;
}


QList<qint64> CProcessHostComp::FindProcessesUsingFiles(const QStringList& filePaths)
{
	QList<qint64> pids;

#ifdef Q_OS_WIN
	if (filePaths.isEmpty()){
		return pids;
	}

	// The Restart Manager finds the processes that have opened a file or loaded it (a DLL, an executable).
	DWORD session = 0;
	WCHAR sessionKey[CCH_RM_SESSION_KEY + 1] = {};
	if (::RmStartSession(&session, 0, sessionKey) != ERROR_SUCCESS){
		return pids;
	}

	std::vector<std::wstring> paths;
	paths.reserve(size_t(filePaths.size()));
	for (const QString& filePath : filePaths){
		paths.push_back(QDir::toNativeSeparators(filePath).toStdWString());
	}

	std::vector<LPCWSTR> pathPtrs;
	pathPtrs.reserve(paths.size());
	for (const std::wstring& path : paths){
		pathPtrs.push_back(path.c_str());
	}

	if (::RmRegisterResources(session, static_cast<UINT>(pathPtrs.size()), pathPtrs.data(), 0, nullptr, 0, nullptr) == ERROR_SUCCESS){
		std::vector<RM_PROCESS_INFO> infos;

		// The list may grow between the calls.
		for (int attempt = 0; attempt < 5; ++attempt){
			UINT neededCount = 0;
			UINT count = static_cast<UINT>(infos.size());
			DWORD rebootReasons = RmRebootReasonNone;
			const DWORD result = ::RmGetList(session, &neededCount, &count, infos.empty() ? nullptr : infos.data(), &rebootReasons);
			if (result == ERROR_SUCCESS){
				for (UINT index = 0; index < count; ++index){
					pids << static_cast<qint64>(infos[index].Process.dwProcessId);
				}

				break;
			}

			if (result != ERROR_MORE_DATA){
				break;
			}

			infos.resize(size_t(neededCount) + 4);
		}
	}

	::RmEndSession(session);
#else
	Q_UNUSED(filePaths);
#endif

	return pids;
}


bool CProcessHostComp::QueryProcessImagePath(qint64 pid, QString& imagePath, QString& errorMessage)
{
	imagePath.clear();
	if (pid <= 0){
		errorMessage = QStringLiteral("Invalid pid");
		return false;
	}
#ifdef Q_OS_WIN
	HANDLE handle = ::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, static_cast<DWORD>(pid));
	if (handle == nullptr || handle == INVALID_HANDLE_VALUE){
		errorMessage = QStringLiteral("OpenProcess(query) failed for pid %1").arg(pid);
		return false;
	}
	wchar_t buffer[MAX_PATH * 4];
	DWORD size = static_cast<DWORD>(sizeof(buffer) / sizeof(buffer[0]));
	const BOOL ok = ::QueryFullProcessImageNameW(handle, 0, buffer, &size);
	::CloseHandle(handle);
	if (!ok){
		errorMessage = QStringLiteral("QueryFullProcessImageName failed for pid %1").arg(pid);
		return false;
	}
	imagePath = QString::fromWCharArray(buffer, static_cast<int>(size));
	return true;
#elif defined(Q_OS_MACOS)
	// macOS has no /proc.
	char buffer[PROC_PIDPATHINFO_MAXSIZE];
	const int length = ::proc_pidpath(static_cast<int>(pid), buffer, sizeof(buffer));
	if (length <= 0){
		errorMessage = QStringLiteral("proc_pidpath failed for pid %1").arg(pid);
		return false;
	}
	imagePath = QString::fromUtf8(buffer, length);
	return true;
#else
	const QString link = QStringLiteral("/proc/%1/exe").arg(pid);
	const QByteArray target = QFile::symLinkTarget(link).toUtf8();
	if (target.isEmpty()){
		// Fallback: readlink
		char buf[4096];
		const ssize_t n = ::readlink(link.toUtf8().constData(), buf, sizeof(buf) - 1);
		if (n <= 0){
			errorMessage = QStringLiteral("Unable to resolve %1").arg(link);
			return false;
		}
		buf[n] = '\0';
		imagePath = QString::fromUtf8(buf);
		return true;
	}
	imagePath = QString::fromUtf8(target);
	return true;
#endif
}


bool CProcessHostComp::IsProcessOfAgentUser(qint64 pid, QString& errorMessage)
{
#ifdef Q_OS_WIN
	// A process of another session (e.g. the desktop of a user while the agent runs as a Windows service) would
	// be started in the session of the agent.
	DWORD processSessionId = 0;
	DWORD agentSessionId = 0;
	if (!::ProcessIdToSessionId(static_cast<DWORD>(pid), &processSessionId) ||
				!::ProcessIdToSessionId(::GetCurrentProcessId(), &agentSessionId)){
		errorMessage = QStringLiteral("Unable to get the session of process %1 (err %2)").arg(pid).arg(static_cast<qulonglong>(::GetLastError()));
		return false;
	}

	if (processSessionId != agentSessionId){
		errorMessage = QStringLiteral("It runs in another session (%1) than the agent (%2)").arg(processSessionId).arg(agentSessionId);
		return false;
	}

	HANDLE processHandle = ::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, static_cast<DWORD>(pid));
	if (processHandle == nullptr || processHandle == INVALID_HANDLE_VALUE){
		errorMessage = QStringLiteral("OpenProcess(query) failed for pid %1 (err %2)").arg(pid).arg(static_cast<qulonglong>(::GetLastError()));
		return false;
	}

	std::vector<BYTE> processUser;
	std::vector<BYTE> agentUser;
	const bool isProcessUserRead = ReadProcessUser(processHandle, processUser);
	::CloseHandle(processHandle);

	if (!isProcessUserRead){
		errorMessage = QStringLiteral("Unable to get the user of process %1: it runs as another user").arg(pid);
		return false;
	}

	if (!ReadProcessUser(::GetCurrentProcess(), agentUser)){
		errorMessage = QStringLiteral("Unable to get the user of the agent (err %1)").arg(static_cast<qulonglong>(::GetLastError()));
		return false;
	}

	if (!::EqualSid(reinterpret_cast<TOKEN_USER*>(processUser.data())->User.Sid, reinterpret_cast<TOKEN_USER*>(agentUser.data())->User.Sid)){
		errorMessage = QStringLiteral("It runs as another user than the agent");
		return false;
	}

	return true;
#elif defined(Q_OS_LINUX)
	const QFileInfo processInfo(QStringLiteral("/proc/%1").arg(pid));
	if (!processInfo.exists()){
		errorMessage = QStringLiteral("Process %1 does not exist").arg(pid);
		return false;
	}

	if (processInfo.ownerId() != static_cast<uint>(::geteuid())){
		errorMessage = QStringLiteral("It runs as another user (UID %1) than the agent (UID %2)").arg(processInfo.ownerId()).arg(static_cast<uint>(::geteuid()));
		return false;
	}

	return true;
#else
	Q_UNUSED(pid);
	errorMessage = QStringLiteral("The user of a process is not known on this system");
	return false;
#endif
}


bool CProcessHostComp::QueryProcessArguments(
			qint64 pid,
			QStringList& arguments,
			QString& nativeArguments,
			QString& workingDirectory,
			QString& errorMessage)
{
	arguments.clear();
	nativeArguments.clear();
	workingDirectory.clear();

#ifdef Q_OS_WIN
	QString commandLine;
	if (!ReadProcessCommandLine(pid, commandLine, errorMessage)){
		return false;
	}

	// The program is the first part of the command line: quoted, or up to the first space. The executable is
	// started by its path (QueryProcessImagePath); the rest is passed as it was.
	int index = 0;
	while (index < commandLine.size() && commandLine[index].isSpace()){
		++index;
	}

	if (index < commandLine.size() && commandLine[index] == QLatin1Char('"')){
		const int closingIndex = commandLine.indexOf(QLatin1Char('"'), index + 1);
		index = closingIndex < 0 ? commandLine.size() : closingIndex + 1;
	}
	else{
		while (index < commandLine.size() && !commandLine[index].isSpace()){
			++index;
		}
	}

	while (index < commandLine.size() && commandLine[index].isSpace()){
		++index;
	}

	nativeArguments = commandLine.mid(index);

	// The working directory of another process is in its memory only: the folder of the executable is used.
	return true;
#elif defined(Q_OS_LINUX)
	QFile commandLineFile(QStringLiteral("/proc/%1/cmdline").arg(pid));
	if (!commandLineFile.open(QIODevice::ReadOnly)){
		errorMessage = QStringLiteral("Unable to read the command line of process %1: %2").arg(pid).arg(commandLineFile.errorString());
		return false;
	}

	// The arguments are separated by NUL, the first one is the program.
	QByteArray data = commandLineFile.readAll();
	if (data.isEmpty()){
		errorMessage = QStringLiteral("The command line of process %1 is empty").arg(pid);
		return false;
	}

	if (data.endsWith('\0')){
		data.chop(1);
	}

	const QList<QByteArray> parts = data.split('\0');
	for (int i = 1; i < parts.count(); ++i){
		arguments << QString::fromLocal8Bit(parts[i]);
	}

	workingDirectory = QFile::symLinkTarget(QStringLiteral("/proc/%1/cwd").arg(pid));

	return true;
#else
	Q_UNUSED(pid);
	errorMessage = QStringLiteral("The command line of a process is not known on this system");
	return false;
#endif
}


bool CProcessHostComp::ImagePathMatches(const QString& actualPath, const QString& expectedProgram)
{
	if (expectedProgram.isEmpty()){
		return true;
	}
	const QFileInfo actualInfo(actualPath);
	const QFileInfo expectedInfo(expectedProgram);
	const QString actualCanon = actualInfo.canonicalFilePath();
	const QString expectedCanon = expectedInfo.canonicalFilePath();
	if (!actualCanon.isEmpty() && !expectedCanon.isEmpty()){
		return QString::compare(actualCanon, expectedCanon, Qt::CaseInsensitive) == 0;
	}
	// Basename fallback (path moved / not fully resolvable).
	return QString::compare(actualInfo.fileName(), expectedInfo.fileName(), Qt::CaseInsensitive) == 0;
}


} // namespace agentinodata
