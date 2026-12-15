// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// Qt includes
#include <QtCore/QObject>

// ACF includes
#include <ilog/TLoggerCompWrap.h>

// Agentino includes
#include <agentinodata/IServiceAutoUpdates.h>
#include <agentinogql/IServiceAutoUpdateRunner.h>


class QTimer;


namespace agentinogql
{


/**
	Makes the automatic updates of the services (agentinodata::IServiceAutoUpdates) when their time comes: every
	CheckInterval seconds it looks for the automatic updates whose next time has come, moves their next time on by their
	period and asks the runner (an instance of CServiceUpdateControllerComp created once for the server) to install the
	latest approved version of the service type on the chosen agents.
	An update the server missed by more than MissedUpdateTolerance minutes (it was not running at its time) is not made
	late, e.g. in the middle of the working day: the next one is made at its time.
	One instance for the server, working on the main thread.
*/
class CServiceAutoUpdateSchedulerComp:
			public QObject,
			public ilog::CLoggerComponentBase
{
	Q_OBJECT
public:
	typedef ilog::CLoggerComponentBase BaseClass;

	I_BEGIN_COMPONENT(CServiceAutoUpdateSchedulerComp);
		I_ASSIGN(m_serviceAutoUpdatesCompPtr, "ServiceAutoUpdates", "Automatic updates of the services: the agents, the time of day and the period", true, "ServiceAutoUpdates");
		I_ASSIGN(m_autoUpdateRunnerCompPtr, "AutoUpdateRunner", "Installs the latest version of a service type on the agents (CServiceUpdateControllerComp created once for the server)", true, "AutoUpdateRunner");
		I_ASSIGN(m_checkIntervalAttrPtr, "CheckInterval", "Time in seconds between the checks of the times of the automatic updates", false, 30);
		I_ASSIGN(m_missedUpdateToleranceAttrPtr, "MissedUpdateTolerance", "Time in minutes an automatic update may be late (the server was not running at its time) to be made still", false, 60);
	I_END_COMPONENT;

	CServiceAutoUpdateSchedulerComp();

protected:
	/**
		Make the automatic updates whose time has come.
	*/
	void CheckAutoUpdates();

	// reimplemented (icomp::CComponentBase)
	virtual void OnComponentCreated() override;
	virtual void OnComponentDestroyed() override;

private:
	I_REF(agentinodata::IServiceAutoUpdates, m_serviceAutoUpdatesCompPtr);
	I_REF(IServiceAutoUpdateRunner, m_autoUpdateRunnerCompPtr);
	I_ATTR(int, m_checkIntervalAttrPtr);
	I_ATTR(int, m_missedUpdateToleranceAttrPtr);

	QTimer* m_checkTimerPtr;
};


} // namespace agentinogql


