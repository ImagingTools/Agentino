// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// Qt includes
#include <QtCore/QMap>
#include <QtCore/QMutex>

// ACF includes
#include <ilog/TLoggerCompWrap.h>
#include <istd/TDelPtr.h>

// Agentino includes
#include <agentinodata/CTerminalSessionManagerComp.h> // CTerminalPtyReaderThread, AGENTINO_TERMINAL_WIN
#include <agentinodata/IRemoteDesktopController.h>


namespace agentinodata
{


/**
	Default implementation of \ref IRemoteDesktopController (Windows; other platforms refuse
	to open a session).

	Each session is one AgentinoDesktopHost process in one Windows session: the console session
	when somebody is logged on to it, otherwise the only active session of a user connected over
	Remote Desktop, otherwise the logon screen of the console. The agent service starts it with
	its own (SYSTEM) token moved to that session, so that capture and input follow the logon,
	lock and UAC screens; an agent started by hand starts it as itself in its own session. Its
	standard input and output are
	anonymous pipes, and only these two handles are inherited
	(\c PROC_THREAD_ATTRIBUTE_HANDLE_LIST): nobody else can talk to the helper. The protocol
	is one JSON object per line (see AgentinoDesktopHost/StdioChannel.h): signaling and state
	from the helper become session events, helper log lines go to the agent log.

	The helper asks the user for confirmation, shows a banner while the session is allowed
	and ends the session on its own (refusal, the banner's button, no viewer for a while).

	Unattended sessions (no confirmation) need both the request of the server (operator with
	the RemoteDesktopUnattended permission) and the local policy of the computer: the value
	\c AllowUnattended = 1 (REG_DWORD) under \c HKLM\\SOFTWARE\\ImagingTools\\Agentino\\RemoteDesktop,
	writable by local administrators only (the installer sets it on request). The server cannot
	change it, so a compromised server does not get unattended access to the computers.

	Ctrl+Alt+Del asked by the operator reaches \c SendSAS of the agent service; Windows honours
	it only when the policy \c SoftwareSASGeneration allows services (the installer sets it).

	\note Thread affinity as in \ref CTerminalSessionManagerComp: process and pipe handles are
	used on this component's thread only (\ref RunOnComponentThread); the event lists are
	guarded by \ref m_mutex so that polling never leaves the worker thread.

	\ingroup RemoteDesktop
*/
class CRemoteDesktopSessionManagerComp:
			public QObject,
			public ilog::CLoggerComponentBase,
			virtual public IRemoteDesktopController
{
	Q_OBJECT
public:
	typedef ilog::CLoggerComponentBase BaseClass;

	I_BEGIN_COMPONENT(CRemoteDesktopSessionManagerComp);
		I_REGISTER_INTERFACE(agentinodata::IRemoteDesktopController)
		I_ASSIGN(m_helperPathAttrPtr, "HelperPath", "Path of AgentinoDesktopHost, absolute or relative to the application directory", false, "AgentinoDesktopHost.exe");
		I_ASSIGN(m_confirmTimeoutAttrPtr, "ConfirmTimeout", "Seconds the user has to allow a session; no answer means refusal", false, 30);
		I_ASSIGN(m_idleTimeoutAttrPtr, "IdleTimeout", "Seconds a session may stay without a connected viewer before the helper ends it", false, 120);
	I_END_COMPONENT;

	// reimplemented (agentinodata::IRemoteDesktopController)
	virtual QByteArray OpenSession(const OpenOptions& options, bool& unattended, QString& errorMessage) override;
	virtual bool SendSignal(const QByteArray& sessionId, const QString& data) override;
	virtual bool CloseSession(const QByteArray& sessionId) override;
	virtual QList<Event> GetEvents(
				const QByteArray& sessionId,
				qint64 fromSequence,
				qint64& nextSequence,
				SessionState& state,
				bool& active) const override;

	// reimplemented (icomp::CComponentBase)
	virtual void OnComponentDestroyed() override;

private:
	struct Session
	{
		QList<Event> events;
		qint64 firstSequence = 0;
		qint64 nextSequence = 0;
		SessionState state = SS_STARTING;
		bool active = true;
		bool viewOnly = false;
		QByteArray pendingOutput; // incomplete line from the helper

#if defined(AGENTINO_TERMINAL_WIN)
		Qt::HANDLE processHandle = nullptr;
		Qt::HANDLE stdinWrite = nullptr;	// agent -> helper
		Qt::HANDLE stdoutRead = nullptr;	// helper -> agent
		istd::TDelPtr<CTerminalPtyReaderThread> readerThreadPtr;
		istd::TDelPtr<QWinEventNotifier> exitNotifierPtr;
#endif
	};

	template <class Func>
	void RunOnComponentThread(Func func);

	QByteArray OpenSessionOnOwnThread(const OpenOptions& options, bool& unattended, QString& errorMessage);
	bool WriteMessageOnOwnThread(const QByteArray& sessionId, const QByteArray& line);
	void OnHelperOutput(const QByteArray& sessionId, const QByteArray& data);
	void OnHelperLine(const QByteArray& sessionId, Session& session, const QByteArray& line);
	void OnHelperExited(const QByteArray& sessionId);
	void AppendEvent(const QByteArray& sessionId, Session& session, const Event& event);
	void SetState(const QByteArray& sessionId, Session& session, SessionState state, const QString& reason);
	/// Forgets the session some time after it ended, so clients can still read the final state.
	void ScheduleRemoval(const QByteArray& sessionId);
	void RemoveSession(const QByteArray& sessionId);
	QString HelperPath() const;
	/// The local policy of this computer: unattended sessions allowed (see the class description).
	static bool IsUnattendedAllowedLocally();
	/// Ctrl+Alt+Del for the session: SendSAS from the agent service.
	void SendSecureAttentionSequence(const QByteArray& sessionId, const Session& session);

private:
	/** Events kept per session; signaling needs a few dozen. */
	static const int MaxSessionEvents = 1000;
	/** Size limit of one signaling message from the viewer, in bytes. */
	static const int MaxSignalBytes = 64 * 1024;
	/** Size limit of one line from the helper, in bytes. */
	static const int MaxLineBytes = 1024 * 1024;
	/** How long an ended session stays readable. */
	static const int EndedSessionKeepMs = 60 * 1000;
	/** How long the helper gets to exit after "close" before it is terminated. */
	static const int CloseGraceMs = 5000;

	I_ATTR(QString, m_helperPathAttrPtr);
	I_ATTR(int, m_confirmTimeoutAttrPtr);
	I_ATTR(int, m_idleTimeoutAttrPtr);

	QMap<QByteArray, Session*> m_sessionMap;
	mutable QRecursiveMutex m_mutex;
};


} // namespace agentinodata
