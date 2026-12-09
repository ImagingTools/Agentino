// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// Qt includes
#include <QtCore/QList>
#include <QtCore/QStringList>

// ACF includes
#include <istd/IChangeable.h>


namespace agentinodata
{


/**
	New versions of the services: the folders that have appeared in the folders of the versions
	(IServiceVersionFolders, "Set service folder" of the versions page) since they were last looked into.
	The folders are looked into when they change (see CServiceVersionUpdatesComp). The folders found in a folder of the versions when it is
	looked into for the first time (e.g. the folder was just set) are not new.

	A new version is shown on the "Installations" page (the service, its operating system family and the
	page in the menu) until the versions page of the service is opened (SetUpdatesViewed). The dialog of
	"Add" of the versions page does not use them: it highlights every folder not added as a version yet.

	The new versions are shared by all the request handlers of the server: an implementation is thread-safe.
	\ingroup Service
*/
class IServiceVersionUpdates: virtual public istd::IChangeable
{
public:
	/**
		The new versions of a service type for an operating system family.
	*/
	struct ServiceUpdate
	{
		QByteArray serviceTypeId;
		QString operatingSystem;
		/**
			Names of the folders of the new versions not seen on the versions page of the service yet.
		*/
		QStringList newVersions;
	};

	/**
		Get the service types and operating system families having new versions not seen yet.
	*/
	virtual QList<ServiceUpdate> GetServiceUpdates() const = 0;

	/**
		The new versions of the service type are seen (its versions page is opened).
		\param operatingSystem	operating system family; empty - all the families of the service type.
	*/
	virtual void SetUpdatesViewed(const QByteArray& serviceTypeId, const QString& operatingSystem) = 0;

	/**
		Look into the folders of the versions now (they are looked into at each of their changes anyway).
	*/
	virtual void CheckUpdates() = 0;
};


} // namespace agentinodata


