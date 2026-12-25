// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// Qt includes
#include <QtCore/QByteArray>
#include <QtCore/QDateTime>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonObject>
#include <QtCore/QJsonValue>
#include <QtCore/QString>
#include <QtCore/QStringList>

// ImtCore includes
#include <imtsettings/CSettingsScript.h>


namespace agentgql
{


/**
	Settings of a service described by a schema in its settings resources (settings/schema.json,
	settings/SettingsModel.js): read and written by the agent with the SettingsModel.js of the service, without its
	configurator. The paths of the schema are relative to the location of the settings: the settings file of the
	service is the legacy settings file of the schema, the location is its path without the legacyFile of the schema.
*/
class CServiceSchemaSettings
{
public:
	/**
		Reads the schema and SettingsModel.js of the service.
		\param servicePath	binary of the service, its settings resources are next to it.
		\param hasSchema	false if the service has no schema (then true is returned).
	*/
	bool ReadScripts(const QString& servicePath, bool& hasSchema, QString& errorMessage);

	/**
		Sets the settings file of the service, the legacy settings file of the schema: it gives the location of the
		settings. Called after ReadScripts.
	*/
	bool SetSettingsFilePath(const QString& settingsFilePath, QString& errorMessage);

	/// ReadScripts and SetSettingsFilePath
	bool Read(const QString& servicePath, const QString& settingsFilePath, bool& hasSchema, QString& errorMessage);

	const imtsettings::CSettingsScript& GetScript() const;

	/// Folder the paths of the schema are relative to
	QString GetLocation() const;

	/// Settings file of the schema (JSON)
	QString GetFilePath() const;

	/// Settings file of the service, the legacy settings file of the schema
	QString GetLegacyFilePath() const;

	/// Modification time of the settings file of the schema, invalid if it does not exist
	QDateTime GetFileTime() const;

	/**
		Path of the parameter of the schema whose values were taken from \a legacyPath of the legacy settings file
		(its legacyPath, e.g. Log/TracingLevel), empty if there is none.
		\param legacyElement	The legacyElement of the parameter, e.g. Interfaces/Interface[Protocol=http] of a
								connection; empty: a parameter without one.
	*/
	QByteArray FindParameterByLegacyPath(const QByteArray& legacyPath, const QByteArray& legacyElement = QByteArray()) const;

	/**
		Values of the settings file of the schema; without the file those of the legacy settings file (the service
		writes its settings file at its next start).
		\param warnings	Values refused and replaced by their defaults.
	*/
	bool LoadValues(QJsonObject& values, QStringList& warnings, QString& errorMessage) const;

	/// Writes the content to the settings file of the schema: through a temporary file, tried again for one second
	bool WriteFile(const QByteArray& fileContent, QString& errorMessage) const;

	/// Serializes the values and writes them to the settings file of the schema
	bool SaveValues(const QJsonObject& values, QString& errorMessage) const;

	/// Value of the parameter \a path (ids separated by '/') in \a values, undefined if it is not there
	static QJsonValue GetValue(const QJsonObject& values, const QByteArray& path);

private:
	imtsettings::CSettingsScript m_script;
	QJsonArray m_parameters;	///< parameters of the schema
	QString m_location;
	QString m_filePath;
	QString m_legacyFilePath;
};


} // namespace agentgql


