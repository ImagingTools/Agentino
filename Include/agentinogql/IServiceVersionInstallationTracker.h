// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// Qt includes
#include <QtCore/QByteArray>
#include <QtCore/QDateTime>
#include <QtCore/QList>
#include <QtCore/QString>

// ACF includes
#include <istd/IChangeable.h>


namespace agentinogql
{


/**
	The installations of the versions of the services started by "Install" of the versions page
	(InstallServiceVersion of Updates.sdl) or by the automatic update of a service, and their states: running until
	the agent reports the result (ReportServiceVersionInstallation) or the agent does not answer. The versions page
	lists the installations of its service type (ServiceVersionInstallationsList, GetInstallations).

	The server handles the requests with a set of handlers per worker thread: the tracker is one component
	of the server shared by them, so all its methods are thread-safe.

	The tracker tells its observers (CF_UPDATING_SERVICES_CHANGED) when a service starts or ends being
	updated: while it is, the server shows the status of the service as UPDATING and refuses to start,
	stop, rename or delete it. The notification is sent outside the lock of the tracker, on the thread
	of the request that changed it.
	Every change of the installation on a service - its start, each stage begun, its result - is written to the
	log of the installation (Installation::log) with its time.
	The user can cancel the installation on an agent (CancelServiceVersionInstallation of Updates.sdl) until the
	service is stopped: the services are marked as being cancelled (RequestServiceInstallationCancel), the agent is
	asked to cancel their updates, its answer ends the cancellation (EndServiceInstallationCancel).
*/
class IServiceVersionInstallationTracker: virtual public istd::IChangeable
{
public:
	enum ChangeFlags
	{
		/**
			A service started or ended being updated (see IsServiceUpdating). A service whose agent
			does not report the result within the timeout ends being updated without a notification:
			it is seen at the next query.
		*/
		CF_UPDATING_SERVICES_CHANGED = 0x5e7a1c30
	};

	enum InstallationState
	{
		IS_RUNNING,
		IS_SUCCEEDED,
		IS_FAILED,
		/**
			The installation was cancelled by the user (RequestServiceInstallationCancel): the agent dropped the
			update before the service was stopped.
		*/
		IS_CANCELLED
	};

	/**
		The installation of the version on a service of an agent.
	*/
	struct ServiceInstallation
	{
		QByteArray agentId;
		QString agentName;
		QByteArray serviceId;
		QString serviceName;
		InstallationState state = IS_RUNNING;
		// Stage the agent has reported last (ServiceVersionInstallation.stage of Updates.sdl: "Download",
		// "Unpack", "Stop", "Copy", "Start"); a failed installation keeps the stage it failed at. Empty until
		// the agent reports the first one.
		QString stage;
		// Progress of the stage in percent (0-100) as the agent has reported it last; -1 if the stage has no progress
		// or the agent does not report it. An ended installation keeps the progress it ended at.
		int progress = -1;
		// Why the installation failed or was cancelled
		QString message;
		// The cancellation of the running installation was requested: the agent has not answered yet
		bool cancelling = false;
	};

	/**
		Events of the log of an installation.
	*/
	enum LogEventType
	{
		/**
			The agent was asked to install the version on the service.
		*/
		LET_STARTED,
		/**
			The agent began a stage (LogEntry::stage).
		*/
		LET_STAGE,
		/**
			The version is installed on the service.
		*/
		LET_SUCCEEDED,
		/**
			The installation on the service failed (LogEntry::message), at the stage LogEntry::stage if the agent
			had reported one.
		*/
		LET_FAILED,
		/**
			The user asked to cancel the installation on the service.
		*/
		LET_CANCEL_REQUESTED,
		/**
			The installation on the service was cancelled (LogEntry::message).
		*/
		LET_CANCELLED,
		/**
			The agent did not cancel the installation on the service (LogEntry::message): it goes on.
		*/
		LET_CANCEL_REFUSED
	};

	/**
		An event of an installation on a service, in the log of the installation.
	*/
	struct LogEntry
	{
		// Time of the event (UTC)
		QDateTime time;
		QByteArray agentId;
		QString agentName;
		QByteArray serviceId;
		QString serviceName;
		LogEventType type = LET_STARTED;
		// LET_STAGE: the stage begun; LET_FAILED: the stage the installation failed at (empty if none was reported)
		QString stage;
		// LET_FAILED, LET_CANCELLED, LET_CANCEL_REFUSED: why
		QString message;
	};

	/**
		An installation of a version on the services of the agents.
	*/
	struct Installation
	{
		QByteArray installationId;
		QString version;
		// The service type and the operating system family of the version
		QByteArray serviceTypeId;
		QString operatingSystem;
		// Started by the automatic update of the service (IServiceAutoUpdateRunner), not by "Install"
		bool automatic = false;
		// Name of the user who started the installation with "Install"; empty if not known or automatic
		QString userName;
		// Time the installation was started (UTC)
		QDateTime startTime;
		QList<ServiceInstallation> services;
		// The events of the installation on all its services, in the order they happened
		QList<LogEntry> log;
	};

	/**
		Create an installation; all its services are running.
		\param installation	the version, its service type and family, who started the installation and its services;
							the ID, the start time and the log are set by the tracker.
		\return ID of the installation.
	*/
	virtual QByteArray CreateInstallation(const Installation& installation) = 0;

	/**
		Get the installation. A service that has been running longer than allowed is failed.
		\return false if the installation does not exist (any more).
	*/
	virtual bool GetInstallation(const QByteArray& installationId, Installation& installation) const = 0;

	/**
		Get the installations of the versions of the service type kept by the tracker (see "Installation history" of the
		versions page), the latest first. A service that has been running longer than allowed is failed.
		\param operatingSystem	the family of the versions; empty for all of them.
	*/
	virtual QList<Installation> GetInstallations(const QByteArray& serviceTypeId, const QString& operatingSystem) const = 0;

	/**
		End the installation on a service of an agent. An ended installation is not changed again.
		A failure of an installation being cancelled (the agent reports the update it has dropped on the cancellation
		before it has answered it) ends it as cancelled.
		\return false if the installation has no such service of the agent.
	*/
	virtual bool FinishServiceInstallation(
				const QByteArray& installationId,
				const QByteArray& agentId,
				const QByteArray& serviceId,
				bool succeeded,
				const QString& message) = 0;

	/**
		Set the stage the installation on a service of an agent has reached and its progress. The stage and
		the progress of an ended installation are not changed. The current stage again changes its progress only.
		\param progress	progress of the stage in percent (0-100), -1 if the stage has no progress.
		\return false if the installation has no such service of the agent.
	*/
	virtual bool SetServiceInstallationStage(
				const QByteArray& installationId,
				const QByteArray& agentId,
				const QByteArray& serviceId,
				const QString& stage,
				int progress) = 0;

	/**
		Mark the running installations on the services of an agent as being cancelled (ServiceInstallation::cancelling):
		those not being cancelled yet, at a stage the agent can cancel (IsCancellableStage).
		\param serviceIds	set to the services marked: the agent is asked to cancel their updates, the answer is
							given to EndServiceInstallationCancel.
		\param errorMessage	why no service is marked.
		\return false if no service is marked.
	*/
	virtual bool RequestServiceInstallationCancel(
				const QByteArray& installationId,
				const QByteArray& agentId,
				QList<QByteArray>& serviceIds,
				QString& errorMessage) = 0;

	/**
		End the cancellation of the installation on a service of an agent with the answer of the agent.
		\param cancelled	the installation is cancelled (with \a message): it ends as cancelled unless it has ended
							already; otherwise it goes on (the agent refused the cancellation: \a message).
		\return false if the installation has no such service of the agent.
	*/
	virtual bool EndServiceInstallationCancel(
				const QByteArray& installationId,
				const QByteArray& agentId,
				const QByteArray& serviceId,
				bool cancelled,
				const QString& message) = 0;

	/**
		Check whether the agent can cancel an installation at the stage it has reported: before the service is stopped
		(no stage yet, "Download" or "Unpack").
	*/
	static bool IsCancellableStage(const QString& stage)
	{
		return stage.isEmpty() || stage == QStringLiteral("Download") || stage == QStringLiteral("Unpack");
	}

	/**
		Check whether a version is being installed on the service: an installation on it is running
		(it has not ended and has not run out of time).
		\param agentId	agent of the service; empty for the service of any agent.
	*/
	virtual bool IsServiceUpdating(const QByteArray& agentId, const QByteArray& serviceId) const = 0;
};


} // namespace agentinogql


