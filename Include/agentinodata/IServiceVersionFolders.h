// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// Qt includes
#include <QtCore/QList>

// ACF includes
#include <istd/IChangeable.h>


namespace agentinodata
{


/**
	Folders on the server the versions of the services are chosen in ("Set service folder" of the
	versions page): one folder per service type and operating system family.
	The folders are shared by all the request handlers of the server: an implementation is thread-safe.
	\ingroup Service
*/
class IServiceVersionFolders: virtual public istd::IChangeable
{
public:
	/**
		The folder of the versions of a service type for an operating system family.
	*/
	struct ServiceFolder
	{
		QByteArray serviceTypeId;
		QString operatingSystem;
		QString path;
	};

	/**
		Get all the folders that are set.
	*/
	virtual QList<ServiceFolder> GetServiceFolders() const = 0;

	/**
		Get the folder of the versions of the service type for the operating system family
		("Windows", "Linux", "macOS" or "Other"). Empty if it is not set.
	*/
	virtual QString GetServiceFolder(const QByteArray& serviceTypeId, const QString& operatingSystem) const = 0;

	/**
		Set the folder of the versions of the service type for the operating system family.
		An empty path removes it.
	*/
	virtual void SetServiceFolder(const QByteArray& serviceTypeId, const QString& operatingSystem, const QString& path) = 0;
};


} // namespace agentinodata


