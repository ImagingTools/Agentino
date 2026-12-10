// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// Qt includes
#include <QtCore/QHash>
#include <QtCore/QProcess>
#include <QtCore/QTimer>

// ACF includes
#include <icomp/CComponentBase.h>
#include <ilog/TLoggerCompWrap.h>

// Agentino includes
#include <agentinodata/IProcessHost.h>


namespace agentinodata
{


/**
	QProcess-based ProcessHost: owns child handles; emits ChildExited on death.
	Supports TryAdopt(pid) for durable re-attach after agent restart.
	No image-name kill; the process table is walked by FindUntrackedProcesses and
	FindFileUsers only (the update of a service). The users of the files are found by the
	Restart Manager on Windows, by /proc/<pid>/fd and /proc/<pid>/maps on Linux.
*/
class CProcessHostComp:
			public QObject,
			public ilog::CLoggerComponentBase,
			virtual public IProcessHost
{
	Q_OBJECT
public:
	typedef ilog::CLoggerComponentBase BaseClass;

	I_BEGIN_COMPONENT(CProcessHostComp);
		I_REGISTER_INTERFACE(IProcessHost);
		I_ASSIGN(m_adoptPollMsAttrPtr, "AdoptPollMs", "Poll interval for adopted PID liveness", false, 1000);
	I_END_COMPONENT;

	// reimplemented (IProcessHost)
	virtual bool Spawn(const SpawnRequest& request, qint64& pid, QString& errorMessage) override;
	virtual bool TryAdopt(const AdoptRequest& request, QString& errorMessage) override;
	virtual bool SignalStop(const QByteArray& serviceId, QString& errorMessage) override;
	virtual bool ForceKill(const QByteArray& serviceId, QString& errorMessage) override;
	virtual bool IsRunning(const QByteArray& serviceId) const override;
	virtual qint64 Pid(const QByteArray& serviceId) const override;
	virtual QList<qint64> FindUntrackedProcesses(const QString& program) const override;
	virtual QHash<QString, QList<qint64>> FindFileUsers(const QStringList& filePaths) const override;
	virtual bool EndUntrackedProcess(qint64 pid, bool force, QString& errorMessage) override;
	virtual QString GetProcessPath(qint64 pid) const override;
	virtual bool GetProcessCommand(qint64 pid, ProcessCommand& command, QString& errorMessage) const override;
	virtual bool StartProcess(const ProcessCommand& command, qint64& pid, QString& errorMessage) override;
	virtual void Release(const QByteArray& serviceId) override;

Q_SIGNALS:
	void ChildExited(const QByteArray& serviceId, int exitCode, QProcess::ExitStatus exitStatus);
	void ChildStarted(const QByteArray& serviceId, qint64 pid);
	void ChildError(const QByteArray& serviceId, QString errorMessage);

protected:
	// reimplemented (icomp::CComponentBase)
	virtual void OnComponentCreated() override;
	virtual void OnComponentDestroyed() override;

private Q_SLOTS:
	void OnProcessFinished(int exitCode, QProcess::ExitStatus exitStatus);
	void OnProcessError(QProcess::ProcessError error);
	void OnProcessStarted();
	void OnAdoptPoll();

private:
	struct Child
	{
		QProcess* process = nullptr;
		qint64 pid = 0;
		bool adopted = false;
		bool stopRequested = false;
		void* nativeHandle = nullptr; // Windows HANDLE for adopted, else nullptr
	};

	QByteArray ServiceIdForSender() const;
	void EnsureAdoptPollTimer();
	void ClearChildEntry(const QByteArray& serviceId, bool killSpawnedIfRunning);
	bool ChildIsAlive(const Child& child) const;
	bool TerminateSpawnedProcess(Child& child, bool force, QString& errorMessage) const;
	bool TerminateOsProcess(const Child& child, bool force, QString& errorMessage) const;

	static bool IsPidAlive(qint64 pid);
	/**
		PIDs of all processes of the system (the agent may not open some of them).
	*/
	static QList<qint64> ListProcessIds();
	/**
		The processes using any of the files (Windows: one session of the Restart Manager).
	*/
	static QList<qint64> FindProcessesUsingFiles(const QStringList& filePaths);
	static bool QueryProcessImagePath(qint64 pid, QString& imagePath, QString& errorMessage);
	/**
		Check that the process runs as the user the agent runs as (on Windows also in its session).
	*/
	static bool IsProcessOfAgentUser(qint64 pid, QString& errorMessage);
	/**
		Read the arguments of the process: on Windows the command line after the program (\a nativeArguments),
		elsewhere the arguments (\a arguments) and the working directory.
	*/
	static bool QueryProcessArguments(
				qint64 pid,
				QStringList& arguments,
				QString& nativeArguments,
				QString& workingDirectory,
				QString& errorMessage);
	static bool ImagePathMatches(const QString& actualPath, const QString& expectedProgram);

private:
	I_ATTR(int, m_adoptPollMsAttrPtr);

	QHash<QByteArray, Child> m_children;
	QTimer* m_adoptPollTimer = nullptr;
	int m_adoptPollMs = 1000;
};


} // namespace agentinodata
