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


namespace
{


// The same value of the settings; a number read from a file and the number given compare as numbers
bool IsSameValue(const QJsonValue& value, const QJsonValue& otherValue)
{
	if (value.isDouble() && otherValue.isDouble()){
		return value.toDouble() == otherValue.toDouble();
	}

	return value == otherValue;
}


} // namespace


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
			const QString& settingsPath,
			QString& errorMessage)
{
	QByteArray qmlContent;
	if (!CSettingsConfiguratorQml::ReadForService(servicePath, qmlContent, errorMessage)){
		return nullptr;
	}

	std::shared_ptr<CSettingsConfiguratorConnectionCollection> collectionPtr(new CSettingsConfiguratorConnectionCollection);
	if (!collectionPtr->Initialize(qmlContent, servicePath, settingsPath, errorMessage)){
		return nullptr;
	}

	return collectionPtr;
}


void CSettingsConfiguratorConnectionCollection::UpdateFromSettingsFile()
{
	QMutexLocker locker(&m_mutex);

	const QDateTime settingsFileTime = GetSettingsFileTime();

	// The values of the schema are read again when its settings file changes; while that file does not exist yet,
	// they are taken from the settings file of the service, then also when that one changes
	if (m_schemaSettingsPtr != nullptr){
		const QDateTime schemaFileTime = m_schemaSettingsPtr->GetFileTime();
		if (schemaFileTime != m_schemaFileTime || (!schemaFileTime.isValid() && settingsFileTime != m_settingsFileTime)){
			UpdateFromSchema();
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
	const auto schemaConnectionIter = m_schemaConnections.constFind(id);
	if (schemaConnectionIter != m_schemaConnections.constEnd()){
		if (!SetSchemaConnection(id, host, httpPort, webSocketPort, errorMessage)){
			qWarning("Unable to set the connection '%s' of the service '%s': %s", id.constData(), qPrintable(m_servicePath), qPrintable(errorMessage));

			return false;
		}

		// All values in the schema: the settings file of the service is written by the service
		const SchemaConnection& schemaConnection = schemaConnectionIter.value();
		if (!schemaConnection.hostPath.isEmpty() && !schemaConnection.httpPortPath.isEmpty() && !schemaConnection.webSocketPortPath.isEmpty()){
			return true;
		}
	}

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

bool CSettingsConfiguratorConnectionCollection::IsTracingLevelTakenLive() const
{
	QMutexLocker locker(&m_mutex);

	return !m_tracingLevelParameterPath.isEmpty() && !m_isTracingLevelRestartRequired;
}


int CSettingsConfiguratorConnectionCollection::GetTracingLevel() const
{
	QMutexLocker locker(&m_mutex);

	return m_tracingLevel;
}


void CSettingsConfiguratorConnectionCollection::SetTracingLevel(int tracingLevel)
{
	QMutexLocker locker(&m_mutex);

	QString errorMessage;
	if (!m_tracingLevelParameterPath.isEmpty()){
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
	:m_tracingLevel(-1),
	m_isTracingLevelRestartRequired(false)
{
	// The same type of the connections as in imtservice::CConnectionCollectionComp
	typedef istd::TSingleFactory<istd::IChangeable, imtservice::CUrlConnectionParam> FactoryConnectionImpl;
	m_collection.RegisterFactory<FactoryConnectionImpl>("ConnectionInfo");
}


bool CSettingsConfiguratorConnectionCollection::Initialize(
			const QByteArray& qmlContent,
			const QString& servicePath,
			const QString& settingsPath,
			QString& errorMessage)
{
	QMutexLocker locker(&m_mutex);

	m_servicePath = servicePath;
	m_configuratorPtr = std::make_unique<CSettingsConfiguratorQml>();
	if (!m_configuratorPtr->Load(qmlContent, servicePath, errorMessage)){
		return false;
	}

	// The settings file the service is registered with in Agentino may be another than the default file of the QML
	m_configuratorPtr->SetSettingsPath(settingsPath);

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

	InitializeSchema(servicePath, m_configuratorPtr->GetConnections(content));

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
			if (!connection.securePath.isEmpty()){
				defaultInterface.SetConnectionFlags(
							imtcom::IServerConnectionInterface::WithSecureMode(defaultInterface.GetConnectionFlags(), connection.isSecure));
			}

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
			urlConnectionParam.SetConnectionFlags(defaultInterface.GetConnectionFlags());

			const QByteArray insertedId = m_collection.InsertNewObject("ConnectionInfo", connection.name, connection.description, &urlConnectionParam, connection.id);
			if (insertedId.isEmpty()){
				qWarning("Unable to insert the connection '%s' of the service '%s'", connection.id.constData(), qPrintable(m_servicePath));
			}
			else if (!connection.securePath.isEmpty()){
				m_secureConnectionIds.insert(insertedId);
			}

			continue;
		}

		// The values in the schema are only copies in the settings file of the service
		QString host = connection.host;
		int httpPort = connection.httpPort;
		int webSocketPort = connection.webSocketPort;
		const auto schemaConnectionIter = m_schemaConnections.constFind(connection.id);
		const imtcom::IServerConnectionInterface* currentInterfacePtr = GetServerConnection(connection.id);
		if ((schemaConnectionIter != m_schemaConnections.constEnd()) && (currentInterfacePtr != nullptr)){
			if (!schemaConnectionIter->hostPath.isEmpty()){
				host = currentInterfacePtr->GetHost();
			}

			if (!schemaConnectionIter->httpPortPath.isEmpty()){
				httpPort = currentInterfacePtr->GetPort(imtcom::IServerConnectionInterface::PT_HTTP);
			}

			if (!schemaConnectionIter->webSocketPortPath.isEmpty()){
				webSocketPort = currentInterfacePtr->GetPort(imtcom::IServerConnectionInterface::PT_WEBSOCKET);
			}
		}

		SetConnectionValues(connection.id, host, httpPort, webSocketPort);

		// The SSL in the settings file is only a copy if it is in the schema
		const bool isSecureInSchema = (schemaConnectionIter != m_schemaConnections.constEnd()) && !schemaConnectionIter->securePath.isEmpty();
		if (!connection.securePath.isEmpty() && !isSecureInSchema){
			SetConnectionSecure(connection.id, connection.isSecure);
		}
	}

	// The level in the settings file is only a copy if it is in the schema
	if (m_tracingLevelParameterPath.isEmpty()){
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


void CSettingsConfiguratorConnectionCollection::SetConnectionValues(const QByteArray& id, const QString& host, int httpPort, int webSocketPort)
{
	imtservice::CUrlConnectionParam* connectionPtr =
				dynamic_cast<imtservice::CUrlConnectionParam*>(const_cast<istd::IChangeable*>(m_collection.GetObjectPtr(id)));
	if (connectionPtr == nullptr){
		return;
	}

	connectionPtr->SetHost(host);
	connectionPtr->SetPort(imtcom::IServerConnectionInterface::PT_HTTP, httpPort);
	connectionPtr->SetPort(imtcom::IServerConnectionInterface::PT_WEBSOCKET, webSocketPort);

	// As imtservice::CConnectionCollectionComp, whose default interface is the interface of the settings: the service
	// listens on the values of its settings file
	const imtcom::IServerConnectionInterface& currentDefaultInterface = connectionPtr->GetDefaultInterface();
	if ((currentDefaultInterface.GetHost() == host)
				&& (currentDefaultInterface.GetPort(imtcom::IServerConnectionInterface::PT_HTTP) == httpPort)
				&& (currentDefaultInterface.GetPort(imtcom::IServerConnectionInterface::PT_WEBSOCKET) == webSocketPort)){
		return;
	}

	imtcom::CServerConnectionInterfaceParam defaultInterface;
	defaultInterface.RegisterProtocol(imtcom::IServerConnectionInterface::PT_HTTP);
	defaultInterface.RegisterProtocol(imtcom::IServerConnectionInterface::PT_WEBSOCKET);
	defaultInterface.SetConnectionFlags(currentDefaultInterface.GetConnectionFlags());
	defaultInterface.SetHost(host);
	defaultInterface.SetPort(imtcom::IServerConnectionInterface::PT_HTTP, httpPort);
	defaultInterface.SetPort(imtcom::IServerConnectionInterface::PT_WEBSOCKET, webSocketPort);
	connectionPtr->SetDefaultServiceInterface(defaultInterface);
}


void CSettingsConfiguratorConnectionCollection::SetConnectionSecure(const QByteArray& id, bool isSecure)
{
	imtservice::CUrlConnectionParam* connectionPtr =
				dynamic_cast<imtservice::CUrlConnectionParam*>(const_cast<istd::IChangeable*>(m_collection.GetObjectPtr(id)));
	if (connectionPtr == nullptr){
		return;
	}

	connectionPtr->SetConnectionFlags(imtcom::IServerConnectionInterface::WithSecureMode(connectionPtr->GetConnectionFlags(), isSecure));

	const imtcom::IServerConnectionInterface& currentDefaultInterface = connectionPtr->GetDefaultInterface();
	const int defaultFlags = imtcom::IServerConnectionInterface::WithSecureMode(currentDefaultInterface.GetConnectionFlags(), isSecure);
	if (currentDefaultInterface.GetConnectionFlags() == defaultFlags){
		return;
	}

	imtcom::CServerConnectionInterfaceParam defaultInterface;
	defaultInterface.RegisterProtocol(imtcom::IServerConnectionInterface::PT_HTTP);
	defaultInterface.RegisterProtocol(imtcom::IServerConnectionInterface::PT_WEBSOCKET);
	defaultInterface.SetConnectionFlags(defaultFlags);
	defaultInterface.SetHost(currentDefaultInterface.GetHost());
	defaultInterface.SetPort(imtcom::IServerConnectionInterface::PT_HTTP, currentDefaultInterface.GetPort(imtcom::IServerConnectionInterface::PT_HTTP));
	defaultInterface.SetPort(imtcom::IServerConnectionInterface::PT_WEBSOCKET, currentDefaultInterface.GetPort(imtcom::IServerConnectionInterface::PT_WEBSOCKET));
	connectionPtr->SetDefaultServiceInterface(defaultInterface);
}


bool CSettingsConfiguratorConnectionCollection::UpdateSecureModes(agentinodata::IServiceInfo& serviceInfo) const
{
	QMutexLocker locker(&m_mutex);

	imtbase::IObjectCollection* inputConnectionsPtr = serviceInfo.GetInputConnections();
	if (inputConnectionsPtr == nullptr){
		return false;
	}

	bool isChanged = false;
	for (const QByteArray& id : m_secureConnectionIds){
		const imtcom::IServerConnectionInterface* currentInterfacePtr = GetServerConnection(id);

		imtbase::IObjectCollection::DataPtr connectionDataPtr;
		if ((currentInterfacePtr == nullptr) || !inputConnectionsPtr->GetObjectData(id, connectionDataPtr)){
			continue;
		}

		imtservice::CUrlConnectionParam* connectionParamPtr = dynamic_cast<imtservice::CUrlConnectionParam*>(connectionDataPtr.GetPtr());
		if (connectionParamPtr == nullptr){
			continue;
		}

		const bool isSecure = (currentInterfacePtr->GetConnectionFlags() & imtcom::IServerConnectionInterface::CF_SECURE) != 0;
		const int connectionFlags = imtcom::IServerConnectionInterface::WithSecureMode(connectionParamPtr->GetConnectionFlags(), isSecure);
		if (connectionParamPtr->GetConnectionFlags() == connectionFlags){
			continue;
		}

		connectionParamPtr->SetConnectionFlags(connectionFlags);
		if (inputConnectionsPtr->SetObjectData(id, *connectionParamPtr)){
			isChanged = true;
		}
	}

	return isChanged;
}


void CSettingsConfiguratorConnectionCollection::InitializeSchema(const QString& servicePath, const CSettingsConfiguratorQml::Connections& connections)
{
	const QByteArray tracingLevelLegacyPath = m_configuratorPtr->GetTracingLevelPath();

	bool hasConnectionPath = false;
	for (const CSettingsConfiguratorQml::Connection& connection : connections){
		hasConnectionPath = hasConnectionPath || !connection.path.isEmpty() || !connection.securePath.isEmpty();
	}

	if (tracingLevelLegacyPath.isEmpty() && !hasConnectionPath){
		return;
	}

	std::unique_ptr<CServiceSchemaSettings> schemaSettingsPtr = std::make_unique<CServiceSchemaSettings>();

	bool hasSchema = false;
	QString errorMessage;
	if (!schemaSettingsPtr->ReadScripts(servicePath, hasSchema, errorMessage)){
		qWarning("Unable to read the schema of the settings of the service '%s', its tracing level and connections are taken from its settings file: %s",
					qPrintable(servicePath),
					qPrintable(errorMessage));

		return;
	}

	if (!hasSchema){
		return;
	}

	// The tracing level: an enum with the levels as the values of its options
	QByteArray tracingLevelParameterPath = schemaSettingsPtr->FindParameterByLegacyPath(tracingLevelLegacyPath);

	// The connections: the elements of the connection in the settings file (see CServerConnectionInterfaceParam)
	QMap<QByteArray, SchemaConnection> schemaConnections;
	for (const CSettingsConfiguratorQml::Connection& connection : connections){
		SchemaConnection schemaConnection;
		if (!connection.path.isEmpty()){
			schemaConnection.hostPath = schemaSettingsPtr->FindParameterByLegacyPath(connection.path, QByteArrayLiteral("Host"));
			schemaConnection.httpPortPath = schemaSettingsPtr->FindParameterByLegacyPath(connection.path, QByteArrayLiteral("Interfaces/Interface[Protocol=http]"));
			schemaConnection.webSocketPortPath = schemaSettingsPtr->FindParameterByLegacyPath(connection.path, QByteArrayLiteral("Interfaces/Interface[Protocol=websocket]"));
		}

		// The SSL switch: a boolean of the schema
		if (!connection.securePath.isEmpty()){
			schemaConnection.securePath = schemaSettingsPtr->FindParameterByLegacyPath(connection.securePath);
		}

		if (!schemaConnection.hostPath.isEmpty()
					|| !schemaConnection.httpPortPath.isEmpty()
					|| !schemaConnection.webSocketPortPath.isEmpty()
					|| !schemaConnection.securePath.isEmpty()){
			schemaConnections.insert(connection.id, schemaConnection);
		}
	}

	if (tracingLevelParameterPath.isEmpty() && schemaConnections.isEmpty()){
		return;
	}

	// The settings file of the service gives the location of the settings of the schema
	if (!schemaSettingsPtr->SetSettingsFilePath(m_settingsPath, errorMessage)){
		qWarning("The tracing level or connections of the service '%s' are in the schema of its settings, but they cannot be found, they are taken from its settings file: %s",
					qPrintable(servicePath),
					qPrintable(errorMessage));

		return;
	}

	QMap<QString, int> options;
	bool isTracingLevelRestartRequired = false;
	if (!tracingLevelParameterPath.isEmpty()){
		QJsonObject info;
		if (!schemaSettingsPtr->GetScript().GetParameterInfo(tracingLevelParameterPath, info, errorMessage)){
			qWarning("Unable to read the tracing level '%s' in the schema of the settings of the service '%s': %s",
						tracingLevelParameterPath.constData(),
						qPrintable(servicePath),
						qPrintable(errorMessage));

			info = QJsonObject();
		}

		isTracingLevelRestartRequired = info.value(QStringLiteral("restart")).toBool();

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
						tracingLevelParameterPath.constData(),
						qPrintable(servicePath));

			tracingLevelParameterPath.clear();
			options.clear();
		}
	}

	if (tracingLevelParameterPath.isEmpty() && schemaConnections.isEmpty()){
		return;
	}

	m_schemaSettingsPtr = std::move(schemaSettingsPtr);
	m_tracingLevelParameterPath = tracingLevelParameterPath;
	m_tracingLevelOptions = options;
	m_isTracingLevelRestartRequired = isTracingLevelRestartRequired;
	m_schemaConnections = schemaConnections;

	UpdateFromSchema();
}


void CSettingsConfiguratorConnectionCollection::UpdateFromSchema()
{
	// Taken before the reading: a change meanwhile is read at the next update
	m_schemaFileTime = m_schemaSettingsPtr->GetFileTime();

	// The refused values are replaced by their defaults; the service reports them
	QJsonObject values;
	QStringList warnings;
	QString errorMessage;
	if (!m_schemaSettingsPtr->LoadValues(values, warnings, errorMessage)){
		qWarning("Unable to read the settings of the schema of the service '%s': %s", qPrintable(m_servicePath), qPrintable(errorMessage));

		return;
	}

	if (!m_tracingLevelParameterPath.isEmpty()){
		const QString optionId = CServiceSchemaSettings::GetValue(values, m_tracingLevelParameterPath).toString();
		if (m_tracingLevelOptions.contains(optionId)){
			m_tracingLevel = m_tracingLevelOptions.value(optionId);
		}
	}

	for (auto iterator = m_schemaConnections.constBegin(); iterator != m_schemaConnections.constEnd(); ++iterator){
		const imtcom::IServerConnectionInterface* currentInterfacePtr = GetServerConnection(iterator.key());
		if (currentInterfacePtr == nullptr){
			continue;
		}

		const SchemaConnection& schemaConnection = iterator.value();
		QString host = currentInterfacePtr->GetHost();
		int httpPort = currentInterfacePtr->GetPort(imtcom::IServerConnectionInterface::PT_HTTP);
		int webSocketPort = currentInterfacePtr->GetPort(imtcom::IServerConnectionInterface::PT_WEBSOCKET);

		const QJsonValue hostValue = CServiceSchemaSettings::GetValue(values, schemaConnection.hostPath);
		if (!schemaConnection.hostPath.isEmpty() && hostValue.isString()){
			host = hostValue.toString();
		}

		const QJsonValue httpPortValue = CServiceSchemaSettings::GetValue(values, schemaConnection.httpPortPath);
		if (!schemaConnection.httpPortPath.isEmpty() && httpPortValue.isDouble()){
			httpPort = httpPortValue.toInt();
		}

		const QJsonValue webSocketPortValue = CServiceSchemaSettings::GetValue(values, schemaConnection.webSocketPortPath);
		if (!schemaConnection.webSocketPortPath.isEmpty() && webSocketPortValue.isDouble()){
			webSocketPort = webSocketPortValue.toInt();
		}

		SetConnectionValues(iterator.key(), host, httpPort, webSocketPort);

		const QJsonValue secureValue = CServiceSchemaSettings::GetValue(values, schemaConnection.securePath);
		if (!schemaConnection.securePath.isEmpty() && secureValue.isBool()){
			SetConnectionSecure(iterator.key(), secureValue.toBool());
		}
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


bool CSettingsConfiguratorConnectionCollection::SetSchemaConnection(
			const QByteArray& id,
			const QString& host,
			int httpPort,
			int webSocketPort,
			QString& errorMessage)
{
	const SchemaConnection schemaConnection = m_schemaConnections.value(id);

	QJsonObject values;
	QStringList warnings;
	if (!m_schemaSettingsPtr->LoadValues(values, warnings, errorMessage)){
		return false;
	}

	// The values are checked by the schema (e.g. the range of a port); unchanged values write nothing: the running
	// service would read the file again
	const QList<QPair<QByteArray, QJsonValue>> changes = {
				{schemaConnection.hostPath, QJsonValue(host)},
				{schemaConnection.httpPortPath, QJsonValue(httpPort)},
				{schemaConnection.webSocketPortPath, QJsonValue(webSocketPort)}};
	bool isChanged = false;
	for (const QPair<QByteArray, QJsonValue>& change : changes){
		if (change.first.isEmpty() || IsSameValue(CServiceSchemaSettings::GetValue(values, change.first), change.second)){
			continue;
		}

		if (!m_schemaSettingsPtr->GetScript().SetValue(values, change.first, change.second, errorMessage)){
			return false;
		}

		isChanged = true;
	}

	if (isChanged && !m_schemaSettingsPtr->SaveValues(values, errorMessage)){
		return false;
	}

	m_schemaFileTime = m_schemaSettingsPtr->GetFileTime();

	// A value that is no parameter of the schema is set with the settings file of the service
	const imtcom::IServerConnectionInterface* currentInterfacePtr = GetServerConnection(id);
	if (currentInterfacePtr != nullptr){
		SetConnectionValues(
					id,
					schemaConnection.hostPath.isEmpty() ? currentInterfacePtr->GetHost() : host,
					schemaConnection.httpPortPath.isEmpty() ? currentInterfacePtr->GetPort(imtcom::IServerConnectionInterface::PT_HTTP) : httpPort,
					schemaConnection.webSocketPortPath.isEmpty() ? currentInterfacePtr->GetPort(imtcom::IServerConnectionInterface::PT_WEBSOCKET) : webSocketPort);
	}

	return true;
}


} // namespace agentgql


