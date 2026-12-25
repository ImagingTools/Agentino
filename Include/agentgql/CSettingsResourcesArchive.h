// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// Qt includes
#include <QtCore/QByteArray>
#include <QtCore/QDateTime>
#include <QtCore/QString>


namespace agentgql
{


/**
	Settings resources of a service: the zip archive <binary name>.settingsResources.zip next to the service binary
	(the binary name without ".exe", e.g. PumaServerPg.settingsResources.zip). The service creates it at build time
	(ImtCore/Config/CMake/SettingsResources.cmake). The files are read from the archive without unpacking it:
	- SettingsConfigurator.qml - the access to the settings file of the service (see CSettingsConfiguratorQml);
	- settingsViewMain.qml - the main QML of the GUI of the settings (an imtgui Configurator), optional.
	The service binary itself is not read: it may be packed or encrypted.
*/
class CSettingsResourcesArchive
{
public:
	enum ReadResult
	{
		RR_FOUND,
		RR_NOT_FOUND,	///< no archive or no such file in it
		RR_ERROR
	};

	static const QString s_settingsConfiguratorFileName;
	static const QString s_settingsViewFileName;

	/**
		Path of the archive of the service binary (whether it exists or not).
	*/
	static QString GetArchivePath(const QString& servicePath);

	/**
		Modification time of the archive of the service binary, invalid if it does not exist.
	*/
	static QDateTime GetArchiveTime(const QString& servicePath);

	/**
		Reads a file of the archive of the service binary into \a data.
	*/
	static ReadResult ReadFile(const QString& servicePath, const QString& fileName, QByteArray& data, QString& errorMessage);
};


} // namespace agentgql


