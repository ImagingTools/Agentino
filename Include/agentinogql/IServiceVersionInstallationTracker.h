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
	(InstallServiceVersion of Updates.sdl) and their states: running until the agent reports the result
	(ReportServiceVersionInstallation) or the agent does not answer.

	The server handles the requests with a set of handlers per worker thread: the tracker is one component
	of the server shared by them, so all its methods are thread-safe.

	The tracker tells its observers (CF_UPDATING_SERVICES_CHANGED) when a service starts or ends being
	updated: while it is, the server shows the status of the service as UPDATING and refuses to start,
	stop, rename or delete it. The notification is sent outside the lock of the tracker, on the thread
	of the request that changed it.
	Every change of the installation on a service - its start, each stage begun, its result - is written to the
	log of the installation (Installation::log) with its time.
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
		IS_FAILED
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
		// Why the installation failed
		QString message;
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
		LET_FAILED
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
		// LET_FAILED: why the installation failed
		QString message;
	};

	/**
		An installation of a version on the services of the agents.
	*/
	struct Installation
	{
		QByteArray installationId;
		QString version;
		QList<ServiceInstallation> services;
		// The events of the installation on all its services, in the order they happened
		QList<LogEntry> log;
	};

	/**
		Create an installation; all its services are running.
		\return ID of the installation.
	*/
	virtual QByteArray CreateInstallation(const QString& version, const QList<ServiceInstallation>& services) = 0;

	/**
		Get the installation. A service that has been running longer than allowed is failed.
		\return false if the installation does not exist (any more).
	*/
	virtual bool GetInstallation(const QByteArray& installationId, Installation& installation) const = 0;

	/**
		End the installation on a service of an agent. An ended installation is not changed again.
		\return false if the installation has no such service of the agent.
	*/
	virtual bool FinishServiceInstallation(
				const QByteArray& installationId,
				const QByteArray& agentId,
				const QByteArray& serviceId,
				bool succeeded,
				const QString& message) = 0;

	/**
		Set the stage the installation on a service of an agent has reached. The stage of an ended
		installation is not changed.
		\return false if the installation has no such service of the agent.
	*/
	virtual bool SetServiceInstallationStage(
				const QByteArray& installationId,
				const QByteArray& agentId,
				const QByteArray& serviceId,
				const QString& stage) = 0;

	/**
		Check whether a version is being installed on the service: an installation on it is running
		(it has not ended and has not run out of time).
		\param agentId	agent of the service; empty for the service of any agent.
	*/
	virtual bool IsServiceUpdating(const QByteArray& agentId, const QByteArray& serviceId) const = 0;
};


} // namespace agentinogql


