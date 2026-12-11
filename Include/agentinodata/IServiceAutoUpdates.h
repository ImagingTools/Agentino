// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// Qt includes
#include <QtCore/QByteArray>
#include <QtCore/QDateTime>
#include <QtCore/QList>
#include <QtCore/QMap>

// ACF includes
#include <istd/IChangeable.h>


namespace agentinodata
{


/**
	Automatic updates of the services ("Auto-update" of the "Update" page): per service type and operating system
	family, the agents whose services of the type the server updates on its own, each of them with its own time of day
	and period in days. When the time of an agent comes the server looks for a version of the service type for the
	family later than the one a service of the agent runs and installs it (agentinogql::CServiceAutoUpdateSchedulerComp).
	The common time of day and period of the service type are the defaults of the agents in the dialog.
	The automatic updates are shared by all the request handlers of the server: an implementation is thread-safe.
	\ingroup Service
*/
class IServiceAutoUpdates: virtual public istd::IChangeable
{
public:
	/**
		The automatic update of the services of the type on one agent.
	*/
	struct AgentAutoUpdate
	{
		QByteArray agentId;
		// Time of day of the update: minutes after midnight, the local time of the server (2:00 by default)
		int timeMinutes = 120;
		// The update is made every periodDays days (every day by default)
		int periodDays = 1;
		// The time of the next update, the local time of the server; set by SetAutoUpdate
		QDateTime nextRunTime;
	};

	/**
		The automatic update of a service type for an operating system family.
	*/
	struct AutoUpdate
	{
		QByteArray serviceTypeId;
		// Operating system family ("Windows", "Linux", "macOS" or "Other")
		QString operatingSystem;
		// The common time of day and period of the service type: the defaults of the agents
		int timeMinutes = 120;
		int periodDays = 1;
		// The agents whose services of the type are updated, each with its time and period
		QList<AgentAutoUpdate> agents;
	};

	/**
		Get all the automatic updates.
	*/
	virtual QList<AutoUpdate> GetAutoUpdates() const = 0;

	/**
		Get the automatic update of the service type for the operating system family.
		\return	false if it is not set.
	*/
	virtual bool GetAutoUpdate(const QByteArray& serviceTypeId, const QString& operatingSystem, AutoUpdate& autoUpdate) const = 0;

	/**
		Set the automatic update of its service type and operating system family. Without agents it is removed.
		The time of the next update of an agent is the next time of day of its update after now; it is kept if the time of
		day and the period of the agent are not changed. The nextRunTime of the agents of the argument is ignored.
	*/
	virtual void SetAutoUpdate(const AutoUpdate& autoUpdate) = 0;

	/**
		Set the times of the next updates of the agents (by agent ID) of the service type for the operating system family:
		the scheduler moves them on once the updates are made or missed. The agents without the automatic update are
		ignored.
	*/
	virtual void SetNextRunTimes(
				const QByteArray& serviceTypeId,
				const QString& operatingSystem,
				const QMap<QByteArray, QDateTime>& nextRunTimes) = 0;
};


} // namespace agentinodata


