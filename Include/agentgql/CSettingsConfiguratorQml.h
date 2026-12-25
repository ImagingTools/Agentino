// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// Qt includes
#include <QtCore/QByteArray>
#include <QtCore/QList>
#include <QtCore/QMutex>
#include <QtCore/QString>
#include <QtCore/QThread>
#include <QtQml/QJSValue>


class QQmlEngine;


namespace agentgql
{


/**
	SettingsConfigurator.qml of a service, run in a QML engine.

	The service creates the file at build time and puts it into its settings resources, the archive next to its binary
	(ImtCore/Config/CMake/SettingsResources.cmake, see CSettingsResourcesArchive); an older service compiled it into
	the resources of its binary. The file knows where the settings file of the service is (depending on the operating
	system and the user), reads and writes it, and gets and sets the connections and the tracing level of the service
	in its content. Agentino calls its functions; the content of the file is not parsed here.

	The QML engine runs in a thread of its own: reading and writing the file are asynchronous in QML and wait for
	the events of that thread, while the calling thread is blocked and processes no events meanwhile.
	The methods may be called from any thread except the thread of the engine.
*/
class CSettingsConfiguratorQml
{
public:
	struct Connection
	{
		QByteArray id;
		QString name;
		QString description;
		QByteArray serviceTypeId;
		int connectionType = 0;	///< 0 - input, 1 - output
		QString host;
		int httpPort = 0;
		int webSocketPort = 0;
		QByteArray path;		///< of the parameter in the settings file, e.g. Server/ServerConnectionInterface; empty for an older archive
		bool isSecure = false;	///< SSL of the connection in the settings file (see securePath)
		QByteArray securePath;	///< of the SSL switch of the connection in the settings file, e.g. SslConfiguration/EnableSsl; empty if none or for an older archive
	};

	typedef QList<Connection> Connections;

	CSettingsConfiguratorQml();
	~CSettingsConfiguratorQml();

	/**
		Reads SettingsConfigurator.qml of a service: from the settings resources of the service binary, else (a service
		built before them) from the resources of the binary.
		\return	false with an empty \a errorMessage if the service has no SettingsConfigurator.qml.
	*/
	static bool ReadForService(const QString& servicePath, QByteArray& qmlContent, QString& errorMessage);

	/**
		Reads SettingsConfigurator.qml from the resources of the binary of a service (a service built before the
		settings resources).
		\return	false with an empty \a errorMessage if the binary has no SettingsConfigurator.qml.
	*/
	static bool ReadFromBinary(const QString& binaryPath, QByteArray& qmlContent, QString& errorMessage);

	/**
		Creates the SettingsConfigurator object from the QML.
		\param binaryPath	binary the QML is read from, for the messages only.
	*/
	bool Load(const QByteArray& qmlContent, const QString& binaryPath, QString& errorMessage);

	/**
		Settings file of the service in place of getSettingsPath() of the QML, e.g. the SettingsPath of the service
		in Agentino; empty: the file of getSettingsPath(). Then readSettings() and writeSettings() of the QML are
		not used: the file is read and written here.
	*/
	void SetSettingsPath(const QString& settingsPath);

	QString GetSettingsPath() const;
	QString GetServiceTypeId() const;
	QString GetServiceVersion() const;

	/**
		Reads the settings file. A missing file gives false with an error message.
	*/
	bool ReadSettings(QString& content, QString& errorMessage) const;
	bool WriteSettings(const QString& content, QString& errorMessage) const;

	/**
		Connections of the service in \a content (empty content: the defaults of the ACC).
	*/
	Connections GetConnections(const QString& content) const;
	int GetTracingLevel(const QString& content) const;

	/**
		Ids of the parameters of the tracing level in the settings file separated by '/' (e.g. Log/TracingLevel),
		empty if the file has no tracing level or SettingsConfigurator.qml does not give its path.
	*/
	QByteArray GetTracingLevelPath() const;

	/**
		SQLite log of the service (getServiceLogPath() of the QML), '/' as separator; empty if the service has none or
		SettingsConfigurator.qml is older than the log in it.
		\param	servicePath	binary of the service, for the locations depending on it.
	*/
	QString GetServiceLogPath(const QString& servicePath) const;

	/**
		Change the connection or the tracing level in \a content.
		\return	false if the content has not the parameter.
	*/
	bool SetConnection(QString& content, const QByteArray& connectionId, const QString& host, int httpPort, int webSocketPort) const;
	bool SetTracingLevel(QString& content, int tracingLevel) const;

private:
	template<typename Function>
	void RunInEngineThread(Function function) const;

	// Methods running in the engine thread
	QJSValue CallFunction(const QString& functionName, const QJSValueList& arguments) const;
	bool CallAsyncFunction(const QString& functionName, QJSValueList arguments, QJSValue& callbackArguments, QString& errorMessage) const;
	QString GetStringProperty(const char* propertyName) const;

	// The settings file of SetSettingsPath()
	static bool ReadSettingsFile(const QString& filePath, QString& content, QString& errorMessage);
	static bool WriteSettingsFile(const QString& filePath, const QString& content, QString& errorMessage);

private:
	mutable QMutex m_mutex;

	QThread m_engineThread;
	QObject* m_engineThreadContextPtr;	///< lives in m_engineThread: functions run there are queued to it
	QQmlEngine* m_enginePtr;			///< lives in m_engineThread
	QObject* m_configuratorPtr;			///< the SettingsConfigurator object, lives in m_engineThread
	QString m_binaryPath;
	QString m_settingsPath;	///< see SetSettingsPath()
};


} // namespace agentgql


