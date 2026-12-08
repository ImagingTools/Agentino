// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// Qt includes
#include <QtCore/QList>
#include <QtCore/QString>
#include <QtCore/QStringList>

// Agentino includes
#include <agentinodata/IServiceStatusProvider.h>


#undef StartService

namespace agentinodata
{


/**
	Interface for controller an service.
	\ingroup Service
*/
class IServiceController: virtual public IServiceStatusProvider
{
public:
	virtual bool StartService(const QByteArray& serviceId) = 0;
	virtual bool StopService(const QByteArray& serviceId) = 0;

	/**
		Take over a process of the service started outside the agent: a running process of the executable of the
		service (IServiceInfo::GetServicePath) the agent does not supervise. The service is running then and
		StopService stops it. A service whose process the agent supervises is left as it is.
		The update of a service uses it: the files of a running process must not be replaced.
		\param isAdopted	Set to \c true if a process was taken over.
		\return	\c false if a process was found but cannot be taken over (\c errorMessage tells why).
	*/
	virtual bool AdoptExternalProcess(const QByteArray& serviceId, bool& isAdopted, QString& errorMessage) = 0;
};


} // namespace agentinodata


