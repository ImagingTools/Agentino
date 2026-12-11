// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// Qt includes
#include <QtCore/QDateTime>
#include <QtCore/QMap>
#include <QtCore/QMutex>

// ACF includes
#include <ilog/TLoggerCompWrap.h>

// Agentino includes
#include <agentinogql/IServiceVersionInstallationTracker.h>


namespace agentinogql
{


/**
	The installations of the versions of the services, kept in memory (see IServiceVersionInstallationTracker).
	A service whose agent has not reported the result within the timeout is failed; the installations are
	forgotten a day after they were started.

	The component is a model (TModelCompWrap in AgentinoGqlPck): the publisher of the statuses of the services
	observes it to show the services being updated.
*/
class CServiceVersionInstallationTrackerComp:
			public ilog::CLoggerComponentBase,
			virtual public IServiceVersionInstallationTracker
{
public:
	typedef ilog::CLoggerComponentBase BaseClass;

	I_BEGIN_COMPONENT(CServiceVersionInstallationTrackerComp);
		I_REGISTER_INTERFACE(IServiceVersionInstallationTracker);
		I_ASSIGN(m_timeoutAttrPtr, "Timeout", "Time in seconds an agent may install a version (download, stop, unpack, start) before the installation is failed", false, 3600);
	I_END_COMPONENT;

	// reimplemented (IServiceVersionInstallationTracker)
	virtual QByteArray CreateInstallation(const Installation& installation) override;
	virtual bool GetInstallation(const QByteArray& installationId, Installation& installation) const override;
	virtual QList<Installation> GetInstallations(const QByteArray& serviceTypeId, const QString& operatingSystem) const override;
	virtual bool FinishServiceInstallation(
				const QByteArray& installationId,
				const QByteArray& agentId,
				const QByteArray& serviceId,
				bool succeeded,
				const QString& message) override;
	virtual bool SetServiceInstallationStage(
				const QByteArray& installationId,
				const QByteArray& agentId,
				const QByteArray& serviceId,
				const QString& stage,
				int progress) override;
	virtual bool RequestServiceInstallationCancel(
				const QByteArray& installationId,
				const QByteArray& agentId,
				QList<QByteArray>& serviceIds,
				QString& errorMessage) override;
	virtual bool EndServiceInstallationCancel(
				const QByteArray& installationId,
				const QByteArray& agentId,
				const QByteArray& serviceId,
				bool cancelled,
				const QString& message) override;
	virtual bool IsServiceUpdating(const QByteArray& agentId, const QByteArray& serviceId) const override;

private:
	struct InstallationRecord
	{
		Installation installation;
		QDateTime startTime;
	};

	/**
		Fail the running services of the installation that have run out of time (the mutex is locked).
	*/
	void CheckTimeout(InstallationRecord& record) const;

	/**
		Write an event of the installation on the service to the log of the installation (the mutex is locked).
		The stage of the entry is the current stage of the service.
	*/
	static void AddLogEntry(
				Installation& installation,
				const ServiceInstallation& service,
				LogEventType type,
				const QString& message = QString());

	int GetTimeout() const;

	/**
		Tell the observers that the services being updated have changed (the mutex must not be locked:
		the observers ask the tracker again).
	*/
	void NotifyUpdatingServicesChanged();

private:
	I_ATTR(int, m_timeoutAttrPtr);

	mutable QMutex m_mutex;
	mutable QMap<QByteArray, InstallationRecord> m_installations;
};


} // namespace agentinogql


