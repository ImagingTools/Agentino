// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// STL includes
#include <memory>

// Qt includes
#include <QtCore/QDateTime>
#include <QtCore/QMap>
#include <QtCore/QRecursiveMutex>

// ImtCore includes
#include <imtbase/CObjectCollection.h>
#include <imtservice/IConnectionCollection.h>

// Agentino includes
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
*/
class CSettingsConfiguratorConnectionCollection: virtual public imtservice::IConnectionCollection
{
public:
	/**
		Creates the collection of the service binary.
		\return	nullptr with an empty \a errorMessage if the service has no SettingsConfigurator.qml.
	*/
	static std::shared_ptr<CSettingsConfiguratorConnectionCollection> CreateForService(const QString& servicePath, QString& errorMessage);

	/**
		Reads the settings file again if it changed since the last reading.
	*/
	void UpdateFromSettingsFile();

	/**
		Path of the settings file of the service.
	*/
	QString GetSettingsPath() const;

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

	bool Initialize(const QByteArray& qmlContent, const QString& servicePath, QString& errorMessage);

	// Fills the connections and the tracing level from the content of the settings file (empty: the defaults)
	void UpdateFromContent(const QString& content, bool isInitial);

	QDateTime GetSettingsFileTime() const;

	// The tracing level as a parameter of the schema of the settings, if the service has one
	void InitializeSchemaTracingLevel(const QString& servicePath);
	void UpdateTracingLevelFromSchema();
	bool SetSchemaTracingLevel(int tracingLevel, QString& errorMessage);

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

	std::unique_ptr<CServiceSchemaSettings> m_schemaSettingsPtr;	///< only if the tracing level is in the schema
	QByteArray m_tracingLevelParameterPath;						///< path of the tracing level in the schema
	QMap<QString, int> m_tracingLevelOptions;					///< tracing levels by the ids of the options
	QDateTime m_schemaFileTime;									///< of the settings file of the schema at the last reading
};


} // namespace agentgql


