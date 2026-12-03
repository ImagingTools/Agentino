// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// Qt includes
#include <QtCore/QString>


namespace agentinogql
{


/**
	Paths of the folders of the service versions: in the version repository ("/<folders>/<version>", '/' only) or on
	the disk of this server.
*/
class CServiceVersionPaths
{
public:
	/**
		The path as the user sees it: a path of the disk of a Windows server (with a drive letter or a UNC prefix) gets the
		separators of Windows, as before; a path of the version repository stays as it is: on a Windows server
		"/A/B" would become "\A\B".
	*/
	static QString GetDisplayPath(const QString& path);

	/**
		Whether \a path is a folder inside \a folder, not the folder itself. The paths are compared by their segments
		and with the letter case on any operating system: they come from the listings, never typed, and the repository
		tells names apart by the case.
	*/
	static bool IsPathInsideFolder(const QString& path, const QString& folder);

	/**
		The folder of a path of the version repository ('/'-separated): "/A/B" -> "/A", "/A" -> "/". Empty for the root
		and for a name without a folder.
	*/
	static QString GetParentPath(const QString& path);
};


} // namespace agentinogql
