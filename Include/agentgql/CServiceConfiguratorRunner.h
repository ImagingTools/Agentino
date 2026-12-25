// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// Qt includes
#include <QtCore/QJsonObject>
#include <QtCore/QString>
#include <QtCore/QStringList>


namespace agentgql
{


/**
	Server configurator of a service, run without its GUI.

	The configurator is the binary <name>ServerConfigurator next to the service binary (e.g. PumaServerConfigurator
	for Puma). An ImtCore configurator (QmlClientFramework) exports and imports its settings on the command line
	(ImtCore CSettingsCommandLineHandlerComp):
	- \c --settings-export=<file>: the settings as its GUI represents them (JSON of a ParamsSet) and the main QML of
	  its GUI, read from its resources;
	- \c --settings-import=<file>: applies the settings; the configurator writes them to the settings file.
	The configurator reads and writes the settings file itself, with the persistence of the application.

	A configurator serves the services of its folder, e.g. a server and its test server with their own settings
	files. The service is given to it with \c --settings-service=<service binary> and \c --settings-file=<settings
	file> (ImtCore imtbase::CCommandLineTools): a configurator that can work with the given file takes it, another
	one refuses the command. A configurator built before ignores them and works with its own settings file.
*/
class CServiceConfiguratorRunner
{
public:
	/**
		Path of the configurator of a service: the first of \a names + "ServerConfigurator" found in the directory
		of the service binary. Empty if there is none.
	*/
	static QString FindConfigurator(const QString& servicePath, const QStringList& names);

	/**
		Name of the binary of the configurator <name>ServerConfigurator (with ".exe" on Windows).
	*/
	static QString GetConfiguratorFileName(const QString& name);

	/**
		Exports the settings: \a settings is the JSON of the ParamsSet, \a qml the main QML of the GUI (empty if the
		configurator gives none).
		\param servicePath, settingsFilePath	the service whose settings are exported and its settings file; not
												given to the configurator if one of them is empty.
		\param isSettingsCommandLineKnown	the configurator is known to support the export (the service has settings
											resources): its binary is not checked, it may be packed or encrypted.
	*/
	static bool ExportSettings(
				const QString& configuratorPath,
				const QString& servicePath,
				const QString& settingsFilePath,
				QJsonObject& settings,
				QString& qml,
				QString& errorMessage,
				bool isSettingsCommandLineKnown = false);

	/**
		Imports the settings (JSON of the ParamsSet). \a currentSettings are the settings after the import.
		\param isSettingsCommandLineKnown	see ExportSettings().
	*/
	static bool ImportSettings(
				const QString& configuratorPath,
				const QString& servicePath,
				const QString& settingsFilePath,
				const QJsonObject& settings,
				QJsonObject& currentSettings,
				QString& errorMessage,
				bool isSettingsCommandLineKnown = false);

private:
	/**
		Runs the configurator with the option and the file: \a content is written to the file before, \a result is
		read from it after.
	*/
	static bool Run(
				const QString& configuratorPath,
				const QString& servicePath,
				const QString& settingsFilePath,
				const QString& option,
				const QJsonObject& content,
				QJsonObject& result,
				QString& errorMessage,
				bool isSettingsCommandLineKnown);

	/**
		A configurator built before the export of the settings would open its GUI instead: the option is looked for
		in the binary before (ImtCore is linked statically). Not needed for a service with settings resources: they
		are created by the same ImtCore that has the export.
	*/
	static bool SupportsSettingsCommandLine(const QString& configuratorPath);
};


} // namespace agentgql


