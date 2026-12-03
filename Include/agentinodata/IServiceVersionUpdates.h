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
	The folders are looked into periodically. The folders found in a folder of the versions when it is
	looked into for the first time (e.g. the folder was just set) are not new.

	A new version is shown in two places, each forgets it on its own:
	- on the "Update" page (the service, its operating system family and the page in the menu) - until
	  the versions page of the service is opened (VS_SERVICE_PAGE);
	- in the dialog of "Add" of the versions page - until the dialog is opened (VS_ADD_DIALOG).

	The new versions are shared by all the request handlers of the server: an implementation is thread-safe.
	\ingroup Service
*/
class IServiceVersionUpdates: virtual public istd::IChangeable
{
public:
	/**
		Where the new versions are seen.
	*/
	enum ViewScope
	{
		/**
			The versions page of the service (the indication of the "Update" page).
		*/
		VS_SERVICE_PAGE = 0x1,

		/**
			The dialog of "Add" of the versions page (the highlighting of the folders of the new versions).
		*/
		VS_ADD_DIALOG = 0x2
	};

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
		/**
			Names of the folders of the new versions not seen in the dialog of "Add" yet.
		*/
		QStringList newAddDialogVersions;
	};

	/**
		Get the service types and operating system families having new versions (not seen somewhere yet).
	*/
	virtual QList<ServiceUpdate> GetServiceUpdates() const = 0;

	/**
		The new versions of the service type are seen.
		\param operatingSystem	operating system family; empty - all the families of the service type.
		\param viewScopes		where the versions are seen: a combination of ViewScope.
	*/
	virtual void SetUpdatesViewed(const QByteArray& serviceTypeId, const QString& operatingSystem, int viewScopes) = 0;

	/**
		Look into the folders of the versions now (they are looked into periodically anyway).
	*/
	virtual void CheckUpdates() = 0;
};


} // namespace agentinodata


