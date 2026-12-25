// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#include <agentgql/CServiceSchemaSettings.h>


// Qt includes
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonDocument>
#include <QtCore/QSaveFile>
#include <QtCore/QThread>

// Agentino includes
#include <agentgql/CSettingsResourcesArchive.h>


namespace agentgql
{


namespace
{


// Writing the settings file of a schema is tried again for one second
const int s_settingsFileWriteAttempts = 20;
const unsigned long s_settingsFileWriteRetryDelay = 50;


// Path of the value parameter of NODES (or of their groups) with the legacy path LEGACY_PATH and the legacy element
// LEGACY_ELEMENT (empty: none)
QByteArray FindLegacyParameter(const QJsonArray& nodes, const QString& parentPath, const QString& legacyPath, const QString& legacyElement)
{
	for (const QJsonValue& nodeValue : nodes){
		const QJsonObject node = nodeValue.toObject();
		const QString id = node.value(QStringLiteral("id")).toString();
		if (id.isEmpty()){
			continue;
		}

		const QString path = parentPath.isEmpty() ? id : parentPath + QLatin1Char('/') + id;
		if (node.value(QStringLiteral("type")).toString() == QStringLiteral("group")){
			const QByteArray foundPath = FindLegacyParameter(node.value(QStringLiteral("parameters")).toArray(), path, legacyPath, legacyElement);
			if (!foundPath.isEmpty()){
				return foundPath;
			}

			continue;
		}

		// Without legacyElement in the schema the value is the parameter itself (or an attribute of it)
		if (node.value(QStringLiteral("legacyPath")).toString() == legacyPath
					&& node.value(QStringLiteral("legacyElement")).toString() == legacyElement){
			return path.toUtf8();
		}
	}

	return QByteArray();
}


} // namespace


// public methods

bool CServiceSchemaSettings::ReadScripts(const QString& servicePath, bool& hasSchema, QString& errorMessage)
{
	hasSchema = false;

	QByteArray schema;
	CSettingsResourcesArchive::ReadResult result = CSettingsResourcesArchive::ReadFile(
				servicePath,
				imtsettings::CSettingsScript::s_schemaFileName,
				schema,
				errorMessage);
	if (result == CSettingsResourcesArchive::RR_NOT_FOUND){
		return true;
	}

	if (result == CSettingsResourcesArchive::RR_ERROR){
		return false;
	}

	QByteArray modelScript;
	result = CSettingsResourcesArchive::ReadFile(servicePath, imtsettings::CSettingsScript::s_modelFileName, modelScript, errorMessage);
	if (result == CSettingsResourcesArchive::RR_NOT_FOUND){
		errorMessage = QString("The settings resources of the service have a schema of the settings but no %1").arg(imtsettings::CSettingsScript::s_modelFileName);
	}

	if (result != CSettingsResourcesArchive::RR_FOUND){
		return false;
	}

	if (!m_script.SetScripts(QString::fromUtf8(modelScript), schema, errorMessage)){
		return false;
	}

	// SetScripts has checked the schema
	m_parameters = QJsonDocument::fromJson(schema).object().value(QStringLiteral("parameters")).toArray();

	hasSchema = true;

	return true;
}


bool CServiceSchemaSettings::SetSettingsFilePath(const QString& settingsFilePath, QString& errorMessage)
{
	// The location of the settings: the settings file of the service without the relative path of the schema
	const QString legacyFilePath = QDir::cleanPath(QDir::fromNativeSeparators(m_script.GetLegacyFilePath()));
	const QString normalizedSettingsPath = QDir::cleanPath(QDir::fromNativeSeparators(settingsFilePath));
	if (legacyFilePath.isEmpty() || !normalizedSettingsPath.endsWith(QStringLiteral("/") + legacyFilePath, Qt::CaseInsensitive)){
		errorMessage = QString("The settings file '%1' of the service is not the legacy settings file '%2' of its schema: the location of the settings is unknown")
					.arg(QDir::toNativeSeparators(settingsFilePath), legacyFilePath);

		return false;
	}

	m_location = normalizedSettingsPath.left(normalizedSettingsPath.size() - legacyFilePath.size() - 1);
	m_filePath = QDir::cleanPath(QDir(m_location).absoluteFilePath(m_script.GetFilePath()));
	m_legacyFilePath = normalizedSettingsPath;

	// Paths of the settings are resolved as the service resolves them (ScriptedSettings)
	m_script.SetLocations(m_location, m_legacyFilePath);

	return true;
}


bool CServiceSchemaSettings::Read(const QString& servicePath, const QString& settingsFilePath, bool& hasSchema, QString& errorMessage)
{
	if (!ReadScripts(servicePath, hasSchema, errorMessage)){
		return false;
	}

	return !hasSchema || SetSettingsFilePath(settingsFilePath, errorMessage);
}


const imtsettings::CSettingsScript& CServiceSchemaSettings::GetScript() const
{
	return m_script;
}


QString CServiceSchemaSettings::GetLocation() const
{
	return m_location;
}


QString CServiceSchemaSettings::GetFilePath() const
{
	return m_filePath;
}


QString CServiceSchemaSettings::GetLegacyFilePath() const
{
	return m_legacyFilePath;
}


QDateTime CServiceSchemaSettings::GetFileTime() const
{
	const QFileInfo fileInfo(m_filePath);
	if (!fileInfo.exists()){
		return QDateTime();
	}

	return fileInfo.lastModified();
}


QByteArray CServiceSchemaSettings::FindParameterByLegacyPath(const QByteArray& legacyPath, const QByteArray& legacyElement) const
{
	if (legacyPath.isEmpty()){
		return QByteArray();
	}

	return FindLegacyParameter(m_parameters, QString(), QString::fromUtf8(legacyPath), QString::fromUtf8(legacyElement));
}


bool CServiceSchemaSettings::LoadValues(QJsonObject& values, QStringList& warnings, QString& errorMessage) const
{
	QByteArray fileContent;
	QByteArray legacyContent;

	QFile file(m_filePath);
	if (file.exists()){
		if (!file.open(QIODevice::ReadOnly)){
			errorMessage = QString("Unable to read the settings file '%1'").arg(QDir::toNativeSeparators(m_filePath));

			return false;
		}

		fileContent = file.readAll();
	}
	else{
		QFile legacyFile(m_legacyFilePath);
		if (legacyFile.exists() && legacyFile.open(QIODevice::ReadOnly)){
			legacyContent = legacyFile.readAll();
		}
	}

	imtsettings::CSettingsScript::ValuesSource source = imtsettings::CSettingsScript::VS_DEFAULTS;
	QStringList legacyMissing;
	if (!m_script.LoadValues(fileContent, legacyContent, values, source, warnings, errorMessage, &legacyMissing)){
		errorMessage = QString("Unable to read the settings file '%1': %2").arg(QDir::toNativeSeparators(m_filePath), errorMessage);

		return false;
	}

	// Parameters missing in the settings file (e.g. new in the schema of the installed version) are taken from the
	// legacy file, as the service takes them; the settings file holds them after the next save
	if (!legacyMissing.isEmpty()){
		QFile legacyFile(m_legacyFilePath);
		if (legacyFile.exists() && legacyFile.open(QIODevice::ReadOnly)){
			legacyContent = legacyFile.readAll();
			if (!m_script.LoadValues(fileContent, legacyContent, values, source, warnings, errorMessage)){
				errorMessage = QString("Unable to read the settings file '%1': %2").arg(QDir::toNativeSeparators(m_filePath), errorMessage);

				return false;
			}
		}
	}

	return true;
}


bool CServiceSchemaSettings::WriteFile(const QByteArray& fileContent, QString& errorMessage) const
{
	const QFileInfo fileInfo(m_filePath);
	if (!fileInfo.absoluteDir().exists() && !QDir().mkpath(fileInfo.absolutePath())){
		errorMessage = QString("Unable to create the folder '%1'").arg(QDir::toNativeSeparators(fileInfo.absolutePath()));

		return false;
	}

	// Through a temporary file: a failed write never damages the settings file. A running service reads the file
	// when its folder changes (e.g. when the configurator has just written the other settings); Windows does not
	// replace a file that is open for reading, so the file is written again for a moment.
	QString writeError;
	for (int attempt = 0; attempt < s_settingsFileWriteAttempts; ++attempt){
		if (attempt > 0){
			QThread::msleep(s_settingsFileWriteRetryDelay);
		}

		QSaveFile saveFile(m_filePath);
		if (saveFile.open(QIODevice::WriteOnly) && saveFile.write(fileContent) == fileContent.size() && saveFile.commit()){
			return true;
		}

		writeError = saveFile.errorString();
	}

	errorMessage = QString("Unable to write the settings file '%1': %2").arg(QDir::toNativeSeparators(m_filePath), writeError);

	return false;
}


bool CServiceSchemaSettings::SaveValues(const QJsonObject& values, QString& errorMessage) const
{
	QByteArray fileContent;
	if (!m_script.SerializeValues(values, fileContent, errorMessage)){
		return false;
	}

	return WriteFile(fileContent, errorMessage);
}


QJsonValue CServiceSchemaSettings::GetValue(const QJsonObject& values, const QByteArray& path)
{
	const QList<QByteArray> ids = path.split('/');

	QJsonObject group = values;
	for (int index = 0; index < ids.size() - 1; ++index){
		group = group.value(QString::fromUtf8(ids[index])).toObject();
	}

	return group.value(QString::fromUtf8(ids.last()));
}


} // namespace agentgql


