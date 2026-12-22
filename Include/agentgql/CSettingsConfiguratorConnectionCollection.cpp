// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#include <agentgql/CSettingsConfiguratorConnectionCollection.h>


// Qt includes
#include <QtCore/QFileInfo>
#include <QtCore/QJsonArray>

// ACF includes
#include <istd/TSingleFactory.h>

// ImtCore includes
#include <imtcom/CServerConnectionInterfaceParam.h>
#include <imtservice/CUrlConnectionParam.h>


namespace agentgql
{


// Reads the settings file, lets CHANGE change the content and writes it (defined first: used by the methods below)
template<typename Change>
bool CSettingsConfiguratorConnectionCollection::ChangeSettings(Change change, QString& errorMessage)
{
	if (!GetSettingsFileTime().isValid()){
		errorMessage = QStringLiteral("The settings file '%1' does not exist yet: the service writes it at its first start").arg(m_settingsPath);

		return false;
	}

	QString content;
	if (!m_configuratorPtr->ReadSettings(content, errorMessage)){
		return false;
	}

	if (!change(content)){
		errorMessage = QStringLiteral("The settings file '%1' has not the parameter").arg(m_settingsPath);

		return false;
	}

	if (!m_configuratorPtr->WriteSettings(content, errorMessage)){
		return false;
	}

	m_settingsFileTime = GetSettingsFileTime();

	UpdateFromContent(content, false);

	return true;
}


// public methods

std::shared_ptr<CSettingsConfiguratorConnectionCollection> CSettingsConfiguratorConnectionCollection::CreateForService(
			const QString& servicePath,
			QString& errorMessage)
{
	QByteArray qmlContent;
	if (!CSettingsConfiguratorQml::ReadForService(servicePath, qmlContent, errorMessage)){
		return nullptr;
	}

	std::shared_ptr<CSettingsConfiguratorConnectionCollection> collectionPtr(new CSettingsConfiguratorConnectionCollection);
	if (!collectionPtr->Initialize(qmlContent, servicePath, errorMessage)){
		return nullptr;
	}

	return collectionPtr;
}


void CSettingsConfiguratorConnectionCollection::UpdateFromSettingsFile()
{
	QMutexLocker locker(&m_mutex);

	const QDateTime settingsFileTime = GetSettingsFileTime();

	// The level of the schema is read again when its settings file changes; while that file does not exist yet, the
	// level is taken from the settings file of the service, then also when that one changes
	if (m_schemaSettingsPtr != nullptr){
		const QDateTime schemaFileTime = m_schemaSettingsPtr->GetFileTime();
		if (schemaFileTime != m_schemaFileTime || (!schemaFileTime.isValid() && settingsFileTime != m_settingsFileTime)){
			UpdateTracingLevelFromSchema();
		}
	}

	if (settingsFileTime == m_settingsFileTime){
		return;
	}

	// A removed file keeps the last values: the service writes it again with them
	if (!settingsFileTime.isValid()){
		m_settingsFileTime = settingsFileTime;

		return;
	}

	QString content;
	QString errorMessage;
	if (!m_configuratorPtr->ReadSettings(content, errorMessage)){
		qWarning("Unable to read the settings of the service '%s': %s", qPrintable(m_servicePath), qPrintable(errorMessage));

		return;
	}

	m_settingsFileTime = settingsFileTime;

	UpdateFromContent(content, false);
}


QString CSettingsConfiguratorConnectionCollection::GetSettingsPath() const
{
	QMutexLocker locker(&m_mutex);

	return m_settingsPath;
}


// reimplemented (imtservice::IConnectionCollection)

QString CSettingsConfiguratorConnectionCollection::GetServiceVersion() const
{
	QMutexLocker locker(&m_mutex);

	return m_serviceVersion;
}


QString CSettingsConfiguratorConnectionCollection::GetServiceTypeId() const
{
	QMutexLocker locker(&m_mutex);

	return m_serviceTypeId;
}


bool CSettingsConfiguratorConnectionCollection::SetServiceTypeId(const QString& /*serviceTypeName*/) const
{
	return false;
}


const imtbase::ICollectionInfo* CSettingsConfiguratorConnectionCollection::GetServerConnectionList() const
{
	return &m_collection;
}


const imtcom::IServerConnectionInterface* CSettingsConfiguratorConnectionCollection::GetServerConnection(const QByteArray& id) const
{
	QMutexLocker locker(&m_mutex);

	return dynamic_cast<imtcom::IServerConnectionInterface*>(const_cast<istd::IChangeable*>(m_collection.GetObjectPtr(id)));
}


const imtservice::IServiceConnectionInfo* CSettingsConfiguratorConnectionCollection::GetConnectionMetaInfo(const QByteArray& id) const
{
	QMutexLocker locker(&m_mutex);

	return dynamic_cast<imtservice::CUrlConnectionParam*>(const_cast<istd::IChangeable*>(m_collection.GetObjectPtr(id)));
}


bool CSettingsConfiguratorConnectionCollection::SetServerConnectionInterface(
			const QByteArray& id,
			const imtcom::IServerConnectionInterface& connectionInterface)
{
	QMutexLocker locker(&m_mutex);

	const imtcom::IServerConnectionInterface* currentInterfacePtr = GetServerConnection(id);
	if (currentInterfacePtr == nullptr){
		return false;
	}

	// A protocol the given interface has not keeps its port
	const imtcom::IServerConnectionInterface::ProtocolTypes protocols = connectionInterface.GetSupportedProtocols();
	const int httpPort = protocols.contains(imtcom::IServerConnectionInterface::PT_HTTP)
				? connectionInterface.GetPort(imtcom::IServerConnectionInterface::PT_HTTP)
				: currentInterfacePtr->GetPort(imtcom::IServerConnectionInterface::PT_HTTP);
	const int webSocketPort = protocols.contains(imtcom::IServerConnectionInterface::PT_WEBSOCKET)
				? connectionInterface.GetPort(imtcom::IServerConnectionInterface::PT_WEBSOCKET)
				: currentInterfacePtr->GetPort(imtcom::IServerConnectionInterface::PT_WEBSOCKET);
	const QString host = connectionInterface.GetHost();

	QString errorMessage;
	const bool retVal = ChangeSettings(
				[&](QString& content){
					return m_configuratorPtr->SetConnection(content, id, host, httpPort, webSocketPort);
				},
				errorMessage);
	if (!retVal){
		qWarning("Unable to set the connection '%s' of the service '%s': %s", id.constData(), qPrintable(m_servicePath), qPrintable(errorMessage));
	}

	return retVal;
}


QByteArray CSettingsConfiguratorConnectionCollection::InsertNewConnection(
			const QByteArray& /*connectionId*/,
			const QUrl& /*url*/,
			imtservice::IServiceConnectionInfo::ConnectionType /*connectionType*/,
			const QString& /*name*/,
			const QString& /*description*/)
{
	// The connections of a service are given by its ACC
	return QByteArray();
}


// reimplemented (ilog::ITracingConfiguration)

int CSettingsConfiguratorConnectionCollection::GetTracingLevel() const
{
	QMutexLocker locker(&m_mutex);

	return m_tracingLevel;
}


void CSettingsConfiguratorConnectionCollection::SetTracingLevel(int tracingLevel)
{
	QMutexLocker locker(&m_mutex);

	QString errorMessage;
	if (m_schemaSettingsPtr != nullptr){
		if (!SetSchemaTracingLevel(tracingLevel, errorMessage)){
			qWarning("Unable to set the tracing level of the service '%s': %s", qPrintable(m_servicePath), qPrintable(errorMessage));
		}

		return;
	}

	const bool isSet = ChangeSettings(
				[&](QString& content){
					return m_configuratorPtr->SetTracingLevel(content, tracingLevel);
				},
				errorMessage);
	if (!isSet){
		qWarning("Unable to set the tracing level of the service '%s': %s", qPrintable(m_servicePath), qPrintable(errorMessage));
	}
}


// private methods

CSettingsConfiguratorConnectionCollection::CSettingsConfiguratorConnectionCollection()
	:m_tracingLevel(-1)
{
	// The same type of the connections as in imtservice::CConnectionCollectionComp
	typedef istd::TSingleFactory<istd::IChangeable, imtservice::CUrlConnectionParam> FactoryConnectionImpl;
	m_collection.RegisterFactory<FactoryConnectionImpl>("ConnectionInfo");
}


bool CSettingsConfiguratorConnectionCollection::Initialize(const QByteArray& qmlContent, const QString& servicePath, QString& errorMessage)
{
	QMutexLocker locker(&m_mutex);

	m_servicePath = servicePath;
	m_configuratorPtr = std::make_unique<CSettingsConfiguratorQml>();
	if (!m_configuratorPtr->Load(qmlContent, servicePath, errorMessage)){
		return false;
	}

	m_serviceTypeId = m_configuratorPtr->GetServiceTypeId();
	m_serviceVersion = m_configuratorPtr->GetServiceVersion();
	m_settingsPath = m_configuratorPtr->GetSettingsPath();
	if (m_settingsPath.isEmpty()){
		errorMessage = QStringLiteral("SettingsConfigurator.qml of '%1' gives no path of the settings file").arg(servicePath);

		return false;
	}

	// The service writes its settings file at the first start: until then the defaults of the ACC are used
	QString content;
	m_settingsFileTime = GetSettingsFileTime();
	if (m_settingsFileTime.isValid()){
		QString readErrorMessage;
		if (!m_configuratorPtr->ReadSettings(content, readErrorMessage)){
			qWarning("Unable to read the settings of the service '%s', the defaults are used: %s", qPrintable(servicePath), qPrintable(readErrorMessage));

			m_settingsFileTime = QDateTime();
		}
	}

	UpdateFromContent(content, true);

	InitializeSchemaTracingLevel(servicePath);

	return true;
}


void CSettingsConfiguratorConnectionCollection::UpdateFromContent(const QString& content, bool isInitial)
{
	const CSettingsConfiguratorQml::Connections connections = m_configuratorPtr->GetConnections(content);
	for (const CSettingsConfiguratorQml::Connection& connection : connections){
		if (isInitial){
			// As imtservice::CConnectionCollectionComp: the default interface is the interface of the settings
			imtcom::CServerConnectionInterfaceParam defaultInterface;
			defaultInterface.RegisterProtocol(imtcom::IServerConnectionInterface::PT_HTTP);
			defaultInterface.RegisterProtocol(imtcom::IServerConnectionInterface::PT_WEBSOCKET);
			defaultInterface.SetHost(connection.host);
			defaultInterface.SetPort(imtcom::IServerConnectionInterface::PT_HTTP, connection.httpPort);
			defaultInterface.SetPort(imtcom::IServerConnectionInterface::PT_WEBSOCKET, connection.webSocketPort);

			imtservice::CUrlConnectionParam urlConnectionParam;
			urlConnectionParam.RegisterProtocol(imtcom::IServerConnectionInterface::PT_HTTP);
			urlConnectionParam.RegisterProtocol(imtcom::IServerConnectionInterface::PT_WEBSOCKET);
			urlConnectionParam.SetServiceTypeId(connection.serviceTypeId);
			urlConnectionParam.SetConnectionType(connection.connectionType == 1
						? imtservice::IServiceConnectionInfo::CT_OUTPUT
						: imtservice::IServiceConnectionInfo::CT_INPUT);
			urlConnectionParam.SetDefaultServiceInterface(defaultInterface);
			urlConnectionParam.SetHost(connection.host);
			urlConnectionParam.SetPort(imtcom::IServerConnectionInterface::PT_HTTP, connection.httpPort);
			urlConnectionParam.SetPort(imtcom::IServerConnectionInterface::PT_WEBSOCKET, connection.webSocketPort);

			const QByteArray insertedId = m_collection.InsertNewObject("ConnectionInfo", connection.name, connection.description, &urlConnectionParam, connection.id);
			if (insertedId.isEmpty()){
				qWarning("Unable to insert the connection '%s' of the service '%s'", connection.id.constData(), qPrintable(m_servicePath));
			}

			continue;
		}

		imtcom::IServerConnectionInterface* connectionInterfacePtr =
					dynamic_cast<imtcom::IServerConnectionInterface*>(const_cast<istd::IChangeable*>(m_collection.GetObjectPtr(connection.id)));
		if (connectionInterfacePtr != nullptr){
			connectionInterfacePtr->SetHost(connection.host);
			connectionInterfacePtr->SetPort(imtcom::IServerConnectionInterface::PT_HTTP, connection.httpPort);
			connectionInterfacePtr->SetPort(imtcom::IServerConnectionInterface::PT_WEBSOCKET, connection.webSocketPort);
		}
	}

	// The level in the settings file is only a copy if it is in the schema
	if (m_schemaSettingsPtr == nullptr){
		m_tracingLevel = m_configuratorPtr->GetTracingLevel(content);
	}
}


QDateTime CSettingsConfiguratorConnectionCollection::GetSettingsFileTime() const
{
	const QFileInfo settingsFileInfo(m_settingsPath);
	if (!settingsFileInfo.exists()){
		return QDateTime();
	}

	return settingsFileInfo.lastModified();
}


void CSettingsConfiguratorConnectionCollection::InitializeSchemaTracingLevel(const QString& servicePath)
{
	const QByteArray legacyPath = m_configuratorPtr->GetTracingLevelPath();
	if (legacyPath.isEmpty()){
		return;
	}

	std::unique_ptr<CServiceSchemaSettings> schemaSettingsPtr = std::make_unique<CServiceSchemaSettings>();

	bool hasSchema = false;
	QString errorMessage;
	if (!schemaSettingsPtr->ReadScripts(servicePath, hasSchema, errorMessage)){
		qWarning("Unable to read the schema of the settings of the service '%s', its tracing level is taken from its settings file: %s",
					qPrintable(servicePath),
					qPrintable(errorMessage));

		return;
	}

	if (!hasSchema){
		return;
	}

	const QByteArray parameterPath = schemaSettingsPtr->FindParameterByLegacyPath(legacyPath);
	if (parameterPath.isEmpty()){
		return;
	}

	// The settings file of the service gives the location of the settings of the schema
	if (!schemaSettingsPtr->SetSettingsFilePath(m_settingsPath, errorMessage)){
		qWarning("The tracing level of the service '%s' is in the schema of its settings, but they cannot be found, the level is taken from its settings file: %s",
					qPrintable(servicePath),
					qPrintable(errorMessage));

		return;
	}

	QJsonObject info;
	if (!schemaSettingsPtr->GetScript().GetParameterInfo(parameterPath, info, errorMessage)){
		qWarning("Unable to read the tracing level '%s' in the schema of the settings of the service '%s': %s",
					parameterPath.constData(),
					qPrintable(servicePath),
					qPrintable(errorMessage));

		return;
	}

	QMap<QString, int> options;
	const QJsonArray optionItems = info.value(QStringLiteral("options")).toArray();
	for (const QJsonValue& optionItem : optionItems){
		const QJsonObject option = optionItem.toObject();
		const QJsonValue level = option.value(QStringLiteral("value"));
		if (level.isDouble()){
			options.insert(option.value(QStringLiteral("id")).toString(), level.toInt());
		}
	}

	if (info.value(QStringLiteral("type")).toString() != QStringLiteral("enum") || options.isEmpty()){
		qWarning("The tracing level '%s' in the schema of the settings of the service '%s' is no enum with the levels as the values of its options, the level is taken from its settings file",
					parameterPath.constData(),
					qPrintable(servicePath));

		return;
	}

	m_schemaSettingsPtr = std::move(schemaSettingsPtr);
	m_tracingLevelParameterPath = parameterPath;
	m_tracingLevelOptions = options;

	UpdateTracingLevelFromSchema();
}


void CSettingsConfiguratorConnectionCollection::UpdateTracingLevelFromSchema()
{
	// Taken before the reading: a change meanwhile is read at the next update
	m_schemaFileTime = m_schemaSettingsPtr->GetFileTime();

	// The refused values are replaced by their defaults; the service reports them
	QJsonObject values;
	QStringList warnings;
	QString errorMessage;
	if (!m_schemaSettingsPtr->LoadValues(values, warnings, errorMessage)){
		qWarning("Unable to read the tracing level of the service '%s': %s", qPrintable(m_servicePath), qPrintable(errorMessage));

		return;
	}

	const QString optionId = CServiceSchemaSettings::GetValue(values, m_tracingLevelParameterPath).toString();
	if (m_tracingLevelOptions.contains(optionId)){
		m_tracingLevel = m_tracingLevelOptions.value(optionId);
	}
}


bool CSettingsConfiguratorConnectionCollection::SetSchemaTracingLevel(int tracingLevel, QString& errorMessage)
{
	// The option of the level, else of the next lower level, else the lowest option
	QString optionId;
	int optionLevel = 0;
	QString lowestOptionId;
	int lowestOptionLevel = 0;
	for (auto iterator = m_tracingLevelOptions.constBegin(); iterator != m_tracingLevelOptions.constEnd(); ++iterator){
		if (lowestOptionId.isEmpty() || iterator.value() < lowestOptionLevel){
			lowestOptionId = iterator.key();
			lowestOptionLevel = iterator.value();
		}

		if (iterator.value() <= tracingLevel && (optionId.isEmpty() || iterator.value() > optionLevel)){
			optionId = iterator.key();
			optionLevel = iterator.value();
		}
	}

	if (optionId.isEmpty()){
		optionId = lowestOptionId;
		optionLevel = lowestOptionLevel;
	}

	QJsonObject values;
	QStringList warnings;
	if (!m_schemaSettingsPtr->LoadValues(values, warnings, errorMessage)){
		return false;
	}

	// An unchanged level writes nothing: the running service would read the file again
	if (CServiceSchemaSettings::GetValue(values, m_tracingLevelParameterPath).toString() != optionId){
		if (!m_schemaSettingsPtr->GetScript().SetValue(values, m_tracingLevelParameterPath, QJsonValue(optionId), errorMessage)
					|| !m_schemaSettingsPtr->SaveValues(values, errorMessage)){
			return false;
		}
	}

	m_schemaFileTime = m_schemaSettingsPtr->GetFileTime();
	m_tracingLevel = optionLevel;

	return true;
}


} // namespace agentgql


