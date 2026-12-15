// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// Qt includes
#include <QtCore/QByteArrayList>
#include <QtCore/QString>

// ACF includes
#include <istd/IPolymorphic.h>


namespace agentinogql
{


/**
	Makes an automatic update of the services (agentinodata::IServiceAutoUpdates) when its time has come: called by the
	scheduler (CServiceAutoUpdateSchedulerComp) on the main thread.
*/
class IServiceAutoUpdateRunner: virtual public istd::IPolymorphic
{
public:
	/**
		Install the latest approved version of the service type added for the operating system family on every service
		of the type of the agents that runs an older version. The installations run on their own: the result is in the
		log and in the installation tracker.
		\return	false if the update could not be made at all (e.g. no approved version of the service type is added for the
				family).
	*/
	virtual bool RunServiceAutoUpdate(
				const QByteArray& serviceTypeId,
				const QString& operatingSystem,
				const QByteArrayList& agentIds,
				QString& errorMessage) const = 0;
};


} // namespace agentinogql


