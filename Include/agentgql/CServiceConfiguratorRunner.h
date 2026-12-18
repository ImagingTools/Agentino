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
		Exports the settings: \a settings is the JSON of the ParamsSet, \a qml the main QML of the GUI.
	*/
	static bool ExportSettings(const QString& configuratorPath, QJsonObject& settings, QString& qml, QString& errorMessage);

	/**
		Imports the settings (JSON of the ParamsSet). \a currentSettings are the settings after the import.
	*/
	static bool ImportSettings(const QString& configuratorPath, const QJsonObject& settings, QJsonObject& currentSettings, QString& errorMessage);

private:
	/**
		Runs the configurator with the option and the file: \a content is written to the file before, \a result is
		read from it after.
	*/
	static bool Run(const QString& configuratorPath, const QString& option, const QJsonObject& content, QJsonObject& result, QString& errorMessage);

	/**
		A configurator built before the export of the settings would open its GUI instead: the option is looked for
		in the binary before (ImtCore is linked statically).
	*/
	static bool SupportsSettingsCommandLine(const QString& configuratorPath);
};


} // namespace agentgql


