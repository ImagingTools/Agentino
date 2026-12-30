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
#else
#	include <sys/stat.h>
#	include <QtCore/QFile>
#	include <QtCore/QSettings>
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
	The local policy file of Linux and macOS allows unattended sessions: it belongs to root and
	nobody else may write to it, nor to its directory (see the class description).
*/
#if !defined(Q_OS_WIN)
bool IsRootOnly(const QString& path)
{
	struct stat info{};
	if (::stat(QFile::encodeName(path).constData(), &info) != 0){
		return false;
	}

	return info.st_uid == 0 && (info.st_mode & (S_IWGRP | S_IWOTH)) == 0;
}
#endif


} // namespace


/**
	\c AllowUnattended=1 in the text of the policy file: lines "Key=Value", # starts a comment.
*/
bool CRemoteDesktopSessionManagerComp::ParseAllowUnattended(const QByteArray& text)
{
	bool retVal = false;
	for (QByteArray line: text.split('\n')){
		const qsizetype comment = line.indexOf('#');
		if (comment >= 0){
			line.truncate(comment);
		}
		const qsizetype separator = line.indexOf('=');
		if (separator <= 0){
			continue;
		}
		if (line.left(separator).trimmed() == "AllowUnattended"){
			const QByteArray value = line.mid(separator + 1).trimmed().toLower();
			retVal = value == "1" || value == "true" || value == "yes";
		}
	}

	return retVal;
}


// public methods} // namespace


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
			sessionPtr->closeRequested = true;
		}

		WriteMessageOnOwnThread(sessionId, line);
		retVal = true;

		// A helper that does not react in time is terminated; its exit ends the session.
		QTimer::singleShot(CloseGraceMs, this, [this, sessionId](){
			QMutexLocker locker(&m_mutex);
			Session* sessionPtr = m_sessionMap.value(sessionId, nullptr);
			if (sessionPtr != nullptr && sessionPtr->processPtr.IsValid() && sessionPtr->processPtr->IsRunning()){
				SendWarningMessage(0, QString("Remote desktop session '%1': helper did not exit, terminating it").arg(QString(sessionId)), "CRemoteDesktopSessionManagerComp");
				sessionPtr->processPtr->Terminate();
			}
		});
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
	QString path = configured.isEmpty() ? QStringLiteral("AgentinoDesktopHost.exe") : configured;
#if !defined(Q_OS_WIN)
	// The same configuration everywhere: no extension outside Windows.
	if (path.endsWith(QStringLiteral(".exe"), Qt::CaseInsensitive)){
		path.chop(4);
	}
#endif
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
#elif defined(Q_OS_MACOS)
	const QString path = QStringLiteral("/Library/Preferences/de.imagingtools.agentino.remotedesktop.plist");
	if (!IsRootOnly(QStringLiteral("/Library/Preferences")) || !IsRootOnly(path)){
		return false;
	}
	const QSettings settings(path, QSettings::NativeFormat);
	const QVariant value = settings.value(QStringLiteral("AllowUnattended"));

	return value.toInt() == 1 || value.toString().compare(QStringLiteral("true"), Qt::CaseInsensitive) == 0;
#else
	const QString path = QStringLiteral("/etc/agentino/remote-desktop.conf");
	if (!IsRootOnly(QStringLiteral("/etc/agentino")) || !IsRootOnly(path)){
		return false;
	}
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly)){
		return false;
	}

	return ParseAllowUnattended(file.read(64 * 1024));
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
	if (!policyAllows || !CDesktopHostProcess::RunsAsSystem()){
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


QByteArray CRemoteDesktopSessionManagerComp::OpenSessionOnOwnThread(const OpenOptions& options, bool& unattended, QString& errorMessage)
{
	// One session at a time. A session the operator asked to close (the server closes the
	// earlier session of the same operator just before) is waited for instead.
	QList<QByteArray> closingSessionIds;
	{
		QMutexLocker locker(&m_mutex);
		for (auto it = m_sessionMap.constBegin(); it != m_sessionMap.constEnd(); ++it){
			const Session* sessionPtr = it.value();
			if (!sessionPtr->active){
				continue;
			}
			if (!sessionPtr->closeRequested){
				errorMessage = QStringLiteral("Unable to open remote desktop session: another session is active on this computer");
				SendErrorMessage(0, errorMessage, "CRemoteDesktopSessionManagerComp");

				return QByteArray();
			}
			closingSessionIds.append(it.key());
		}
	}
	for (const QByteArray& closingSessionId: closingSessionIds){
		SendInfoMessage(0, QString("Remote desktop session '%1': waiting for its end before a new session").arg(QString(closingSessionId)), "CRemoteDesktopSessionManagerComp");

		// Sessions are removed on this thread only: the pointer stays valid here.
		Session* sessionPtr = nullptr;
		{
			QMutexLocker locker(&m_mutex);
			sessionPtr = m_sessionMap.value(closingSessionId, nullptr);
		}
		if (sessionPtr == nullptr){
			continue;
		}
		if (sessionPtr->processPtr.IsValid()){
			sessionPtr->processPtr->disconnect(this);
			sessionPtr->processPtr->Stop(CloseGraceMs);
		}

		QMutexLocker locker(&m_mutex);
		if (sessionPtr->active){
			SetState(closingSessionId, *sessionPtr, SS_CLOSED, QStringLiteral("replaced"));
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

	istd::TDelPtr<CDesktopHostProcess> processPtr(CDesktopHostProcess::Create());
	if (!processPtr.IsValid()){
		errorMessage = QStringLiteral("Remote desktop is not supported on this platform");
		SendErrorMessage(0, errorMessage, "CRemoteDesktopSessionManagerComp");

		return QByteArray();
	}

	QString sessionDescription;
	if (!processPtr->Start(program, arguments, sessionDescription, errorMessage)){
		errorMessage = QStringLiteral("Unable to open remote desktop session: ") + errorMessage;
		SendErrorMessage(0, errorMessage, "CRemoteDesktopSessionManagerComp");

		return QByteArray();
	}

	// Ahead of every signal: the helper takes the servers for the connections it makes.
	QString writeError;
	if (!options.iceServers.isEmpty() && !processPtr->Write(IceServersMessage(options.iceServers), writeError)){
		SendWarningMessage(0, QString("Remote desktop: the servers of the connection not passed to the helper (%1), the local network only").arg(writeError), "CRemoteDesktopSessionManagerComp");
	}

	const QByteArray sessionId = QByteArrayLiteral("rd-") + QUuid::createUuid().toByteArray(QUuid::Id128);

	QMutexLocker locker(&m_mutex);

	Session* sessionPtr = new Session;
	sessionPtr->viewOnly = options.viewOnly;
	m_sessionMap.insert(sessionId, sessionPtr);

	// Handlers look the session up by id: once removed, a queued handler does nothing.
	connect(processPtr.GetPtr(), &CDesktopHostProcess::OutputRead, this, [this, sessionId](const QByteArray& data){
		OnHelperOutput(sessionId, data);
	});
	connect(processPtr.GetPtr(), &CDesktopHostProcess::Exited, this, [this, sessionId](){
		OnHelperExited(sessionId);
	});
	sessionPtr->processPtr.SetPtr(processPtr.PopPtr());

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
	CDesktopHostProcess* processPtr = nullptr;
	{
		QMutexLocker locker(&m_mutex);
		Session* sessionPtr = m_sessionMap.value(sessionId, nullptr);
		if (sessionPtr == nullptr || !sessionPtr->active || !sessionPtr->processPtr.IsValid()){
			return false;
		}
		processPtr = sessionPtr->processPtr.GetPtr();
	}

	// The process is removed on this thread only, so it stays valid without the lock.
	QString errorMessage;
	if (!processPtr->Write(line, errorMessage)){
		SendWarningMessage(0, QString("Remote desktop session '%1': helper does not accept input (%2)").arg(QString(sessionId), errorMessage), "CRemoteDesktopSessionManagerComp");

		return false;
	}

	return true;
}


void CRemoteDesktopSessionManagerComp::OnHelperExited(const QByteArray& sessionId)
{
	QMutexLocker locker(&m_mutex);

	Session* sessionPtr = m_sessionMap.value(sessionId, nullptr);
	if (sessionPtr == nullptr || !sessionPtr->processPtr.IsValid()){
		return;
	}

	const int exitCode = sessionPtr->processPtr->ExitCode();

	SendInfoMessage(0, QString("Remote desktop session '%1': helper exited with code %2").arg(QString(sessionId)).arg(exitCode), "CRemoteDesktopSessionManagerComp");

	// The last lines of the helper (its final state with the reason) may still be on their way
	// through the reader: give them a moment before ending the session here.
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

	if (sessionPtr->processPtr.IsValid()){
		sessionPtr->processPtr->disconnect(this);
		sessionPtr->processPtr->Stop(3000);
	}

	delete sessionPtr;
}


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
