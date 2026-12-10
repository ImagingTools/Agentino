// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// Qt includes
#include <QtCore/QByteArray>
#include <QtCore/QHash>
#include <QtCore/QList>
#include <QtCore/QString>
#include <QtCore/QStringList>

// ACF includes
#include <istd/IChangeable.h>


namespace agentinodata
{


/**
	OS port: owns one supervised child process handle per service.
	Death is reported via callback — no process-table scans.

	Adoption (Architecture residual #4): re-attach by **explicit PID** from durable
	supervisor state after agent restart. Image path is verified when provided.
	No image-name kill. The only table walks are FindUntrackedProcesses and FindFileUsers:
	the update of a service looks for the processes of its executable started outside the
	agent and for the processes using its files.

	Derives from istd::IChangeable so the ACF model-component wrapper
	(TModelCompWrap on registration) has the change interface to override.
*/
class IProcessHost: virtual public istd::IChangeable
{
public:
	struct SpawnRequest
	{
		QByteArray serviceId;
		QString program;
		QStringList arguments;
		QString workingDirectory;
	};

	struct AdoptRequest
	{
		QByteArray serviceId;
		qint64 pid = 0;
		/** If non-empty, process image path must match (canonical or basename). */
		QString expectedProgram;
	};

	/**
		The command a running process was started with: the update of a service reads it before it ends a process
		of a replaced executable, to start the process again after the update (GetProcessCommand, StartProcess).
	*/
	struct ProcessCommand
	{
		qint64 pid = 0;
		/** Path of the executable of the process. */
		QString program;
		/** Arguments of the process (not on Windows: see nativeArguments). */
		QStringList arguments;
		/** Windows: the command line after the program, as it was (its quoting is kept). */
		QString nativeArguments;
		/** Working directory of the process; on Windows the folder of the executable (it is not readable there). */
		QString workingDirectory;
		/** Why the process cannot be started again (the command is not known, or it runs as another user). */
		QString errorMessage;
	};

	virtual bool Spawn(const SpawnRequest& request, qint64& pid, QString& errorMessage) = 0;
	/**
		Attach to an existing OS process by PID (no spawn). Used after agent restart
		when durable state still lists a live child. Fails closed on path mismatch.
	*/
	virtual bool TryAdopt(const AdoptRequest& request, QString& errorMessage) = 0;
	virtual bool SignalStop(const QByteArray& serviceId, QString& errorMessage) = 0;
	virtual bool ForceKill(const QByteArray& serviceId, QString& errorMessage) = 0;
	virtual bool IsRunning(const QByteArray& serviceId) const = 0;
	virtual qint64 Pid(const QByteArray& serviceId) const = 0;
	/**
		PIDs of the running processes of the executable \a program (compared by the canonical
		path) that the host does not track: started outside the agent, or left by a start script.
		Walks the process table: for the update of a service only, whose files must not be
		replaced while a process of them runs.
	*/
	virtual QList<qint64> FindUntrackedProcesses(const QString& program) const = 0;
	/**
		The processes using the files \a filePaths (they have opened, loaded or run them), by the
		files: the keys are the paths as given, only the used files are listed. The agent itself
		is included. Walks the process table: for the update of a service only. Nothing is found
		on macOS: a file in use is replaced there anyway (the old one is unlinked).
	*/
	virtual QHash<QString, QList<qint64>> FindFileUsers(const QStringList& filePaths) const = 0;
	/**
		End a process the host does not track (not the agent itself): \a force kills it,
		otherwise it is asked to end (SIGTERM); on Windows it is terminated either way.
	*/
	virtual bool EndUntrackedProcess(qint64 pid, bool force, QString& errorMessage) = 0;
	/**
		Path of the executable of a process; empty if it is not known.
	*/
	virtual QString GetProcessPath(qint64 pid) const = 0;
	/**
		The command the process \a pid was started with, to start it again (StartProcess). Only a process of the
		user the agent runs as (on Windows also in its session) can be started again: the agent does not start
		the program of another user with its arguments under its own account.
		\return	\c false if the command is not known or the process runs as another user (\a errorMessage tells why).
	*/
	virtual bool GetProcessCommand(qint64 pid, ProcessCommand& command, QString& errorMessage) const = 0;
	/**
		Start a process with the command (GetProcessCommand) detached from the agent: it is not supervised and
		keeps running when the agent ends. It gets the environment of the agent.
	*/
	virtual bool StartProcess(const ProcessCommand& command, qint64& pid, QString& errorMessage) = 0;
	/**
		Drop tracking for \a serviceId. Does not kill an adopted process
		(use ForceKill/SignalStop for intentional stop). Spawned QProcess children
		that are still running are killed (agent-owned).
	*/
	virtual void Release(const QByteArray& serviceId) = 0;
};


} // namespace agentinodata
