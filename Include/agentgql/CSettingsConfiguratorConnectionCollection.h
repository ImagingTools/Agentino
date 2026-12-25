// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// STL includes
#include <memory>

// Qt includes
#include <QtCore/QDateTime>
#include <QtCore/QMap>
#include <QtCore/QRecursiveMutex>
#include <QtCore/QSet>

// ImtCore includes
#include <imtbase/CObjectCollection.h>
#include <imtservice/IConnectionCollection.h>

// Agentino includes
#include <agentinodata/IServiceInfo.h>
#include <agentgql/CServiceSchemaSettings.h>
#include <agentgql/CSettingsConfiguratorQml.h>


namespace agentgql
{


/**
	Connections and tracing level of a service from its settings file, over SettingsConfigurator.qml in the settings
	resources of the service (see CSettingsConfiguratorQml). Replaces the connection collection of the
	ServiceSettings plug-in of the service (imtservice::CConnectionCollectionComp): the same ids, types and default
	interfaces of the connections; a change is written to the settings file.

	The tracing level of a service whose settings are described by a schema (CServiceSchemaSettings) is a parameter
	of the schema of the type enum, whose legacyPath is the path of the tracing level in the settings file: it is read
	from and written to the settings file of the schema (JSON), as the service itself does. The level is the value of
	the option; a level without an option gives the option of the next lower value (e.g. 4 the highest option).

	The host and the ports of a connection may be parameters of the schema too: their legacyPath is the path of the
	connection in the settings file (e.g. Server/ServerConnectionInterface), their legacyElement the element there
	(Host, Interfaces/Interface[Protocol=http], Interfaces/Interface[Protocol=websocket]). Those are read from and
	written to the settings file of the schema; a value that is no parameter of the schema stays in the settings file
	of the service. The default interface of a connection follows its values, as the service listens on them (the
	proxy of the agent connects to it).

	A connection whose SSL is switched in the settings (ExternalEnableSSL of its interface in the ACC, securePath in
	SettingsConfigurator.qml) is secure (CF_SECURE) while the switch is on: the switch is read from the settings file,
	or from the settings file of the schema if it is a parameter there (its legacyPath is the path of the switch). The
	SSL is not changed over the collection: it is changed in the settings of the service.
*/
class CSettingsConfiguratorConnectionCollection: virtual public imtservice::IConnectionCollection
{
public:
	/**
		Creates the collection of the service binary.
		\param settingsPath	settings file of the service (its SettingsPath in Agentino), empty: the file of
							getSettingsPath() of SettingsConfigurator.qml.
		\return	nullptr with an empty \a errorMessage if the service has no SettingsConfigurator.qml.
	*/
	static std::shared_ptr<CSettingsConfiguratorConnectionCollection> CreateForService(
				const QString& servicePath,
				const QString& settingsPath,
				QString& errorMessage);

	/**
		Reads the settings file again if it changed since the last reading.
	*/
	void UpdateFromSettingsFile();

	/**
		Path of the settings file of the service.
	*/
	QString GetSettingsPath() const;

	/**
		Whether the running service takes a new tracing level without a restart: the level is a parameter of the
		schema of its settings without "restart", and the service watches the settings file of the schema.
	*/
	bool IsTracingLevelTakenLive() const;

	/**
		Takes the SSL of the connections whose SSL is switched in the settings of the service into the input
		connections of \a serviceInfo: the editor of the service shows it, it cannot change it.
		\return	true if \a serviceInfo was changed.
	*/
	bool UpdateSecureModes(agentinodata::IServiceInfo& serviceInfo) const;

	// reimplemented (imtservice::IConnectionCollection)
	virtual QString GetServiceVersion() const override;
	virtual QString GetServiceTypeId() const override;
	virtual bool SetServiceTypeId(const QString& serviceTypeName) const override;
	virtual const imtbase::ICollectionInfo* GetServerConnectionList() const override;
	virtual const imtcom::IServerConnectionInterface* GetServerConnection(const QByteArray& id) const override;
	virtual const imtservice::IServiceConnectionInfo* GetConnectionMetaInfo(const QByteArray& id) const override;
	virtual bool SetServerConnectionInterface(const QByteArray& id, const imtcom::IServerConnectionInterface& connectionInterface) override;
	virtual QByteArray InsertNewConnection(
				const QByteArray& connectionId,
				const QUrl& url,
				imtservice::IServiceConnectionInfo::ConnectionType connectionType,
				const QString& name = QString(),
				const QString& description = QString()) override;

	// reimplemented (ilog::ITracingConfiguration)
	virtual int GetTracingLevel() const override;
	virtual void SetTracingLevel(int tracingLevel) override;

private:
	CSettingsConfiguratorConnectionCollection();

	bool Initialize(const QByteArray& qmlContent, const QString& servicePath, const QString& settingsPath, QString& errorMessage);

	// Fills the connections and the tracing level from the content of the settings file (empty: the defaults)
	void UpdateFromContent(const QString& content, bool isInitial);

	QDateTime GetSettingsFileTime() const;

	// The values of the connection and of its default interface
	void SetConnectionValues(const QByteArray& id, const QString& host, int httpPort, int webSocketPort);

	// The SSL of the connection and of its default interface
	void SetConnectionSecure(const QByteArray& id, bool isSecure);

	// The tracing level and the connections as parameters of the schema of the settings, if the service has one
	void InitializeSchema(const QString& servicePath, const CSettingsConfiguratorQml::Connections& connections);
	void UpdateFromSchema();
	bool SetSchemaTracingLevel(int tracingLevel, QString& errorMessage);
	bool SetSchemaConnection(const QByteArray& id, const QString& host, int httpPort, int webSocketPort, QString& errorMessage);

	// Reads the settings file, lets 'change' change the content and writes it
	template<typename Change>
	bool ChangeSettings(Change change, QString& errorMessage);

private:
	mutable QRecursiveMutex m_mutex;

	std::unique_ptr<CSettingsConfiguratorQml> m_configuratorPtr;
	QString m_servicePath;
	QString m_settingsPath;
	QDateTime m_settingsFileTime;	///< modification time of the settings file at the last reading, invalid if missing
	QString m_serviceTypeId;
	QString m_serviceVersion;
	int m_tracingLevel;
	imtbase::CObjectCollection m_collection;

	// The parameters of the schema of a connection, empty if a value is none
	struct SchemaConnection
	{
		QByteArray hostPath;
		QByteArray httpPortPath;
		QByteArray webSocketPortPath;
		QByteArray securePath;
	};

	QSet<QByteArray> m_secureConnectionIds;						///< the connections whose SSL is switched in the settings

	std::unique_ptr<CServiceSchemaSettings> m_schemaSettingsPtr;	///< only if the tracing level or a connection is in the schema
	QByteArray m_tracingLevelParameterPath;						///< path of the tracing level in the schema, empty if it is not there
	QMap<QString, int> m_tracingLevelOptions;					///< tracing levels by the ids of the options
	bool m_isTracingLevelRestartRequired;						///< "restart" of the tracing level in the schema
	QMap<QByteArray, SchemaConnection> m_schemaConnections;		///< the connections in the schema by their ids
	QDateTime m_schemaFileTime;									///< of the settings file of the schema at the last reading
};


} // namespace agentgql


