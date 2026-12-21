// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#include <agentgql/CSettingsConfiguratorConnectionCollection.h>


// Qt includes
#include <QtCore/QFileInfo>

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

	m_tracingLevel = m_configuratorPtr->GetTracingLevel(content);
}


QDateTime CSettingsConfiguratorConnectionCollection::GetSettingsFileTime() const
{
	const QFileInfo settingsFileInfo(m_settingsPath);
	if (!settingsFileInfo.exists()){
		return QDateTime();
	}

	return settingsFileInfo.lastModified();
}


} // namespace agentgql


