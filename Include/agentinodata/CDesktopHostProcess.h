// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// Qt includes
#include <QtCore/QObject>
#include <QtCore/QStringList>


namespace agentinodata
{


/**
	One AgentinoDesktopHost process on the screen of a user, with its standard input and output:
	the protocol of one JSON object per line (see AgentinoDesktopHost/StdioChannel.h). Only the
	agent holds the other ends of the two pipes.

	Where the helper runs (platform implementations, see \ref Create):
	- Windows: the agent service (LocalSystem) starts it with its own token moved to the chosen
	  Windows session, so that capture and input follow the logon, lock and UAC screens; an agent
	  started by hand starts it as itself in its own session;
	- Linux: the agent running as root starts it as the user of the active session of \c seat0
	  (logind), with the display variables of that session; otherwise as itself;
	- macOS: the agent running as root (LaunchDaemon) cannot start a process in the session of a
	  user; launchd keeps a helper waiting in every session (launch agent), it connects to a Unix
	  socket of the agent, and the one on the screen of the computer takes the session (its
	  connection is then its input and output). An agent started by hand starts it as itself.

	\note Used on the thread that created it only; the signals come on that thread.

	\ingroup RemoteDesktop
*/
class CDesktopHostProcess: public QObject
{
	Q_OBJECT
public:
	/// The implementation of this platform, null where the helper cannot be started.
	static CDesktopHostProcess* Create();
	/// True when the agent runs as the system account (LocalSystem, root).
	static bool RunsAsSystem();

	/**
		Starts the helper.
		\param sessionDescription Where it runs, for the log.
	*/
	virtual bool Start(const QString& program, const QStringList& arguments, QString& sessionDescription, QString& errorMessage) = 0;
	/// Writes all of \p data to the input of the helper.
	virtual bool Write(const QByteArray& data, QString& errorMessage) = 0;
	virtual bool IsRunning() const = 0;
	virtual int ExitCode() const = 0;
	/// Ends the helper at once.
	virtual void Terminate() = 0;
	/**
		Ends the input (the helper exits on it), waits up to \p waitMs for the exit, then
		terminates the helper; releases the process and the pipes.
	*/
	virtual void Stop(int waitMs) = 0;

Q_SIGNALS:
	/// Bytes from the output of the helper, not split into lines.
	void OutputRead(const QByteArray& data);
	void Exited();

protected:
	CDesktopHostProcess() = default;
};


} // namespace agentinodata


