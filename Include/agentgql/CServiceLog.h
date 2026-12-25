// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// imtbase/TPluginManager.h includes <windows.h>: keep it lean, otherwise DDEML macros
// (e.g. ST_CONNECTED) leak into the package registry and break other headers there.
#if defined(_WIN32) && !defined(WIN32_LEAN_AND_MEAN)
#	define WIN32_LEAN_AND_MEAN
#endif

// Qt includes
#include <QtCore/QMutex>
#include <QtCore/QPair>

// ACF includes
#include <icomp/TFactoryMember.h>

// ImtCore includes
#include <imtbase/IObjectCollection.h>
#include <imtbase/PluginInterface.h>
#include <imtbase/TPluginManager.h>
#include <imtservice/IObjectCollectionPlugin.h>


IMT_DECLARE_PLUGIN_INTERFACE(ServiceLog, imtservice::IObjectCollectionPlugin);


namespace agentgql
{


/**
	Access of the agent to the logs of the services.

	The settings resources of a service tell where the service writes its SQLite log (getServiceLogPath() of its
	SettingsConfigurator.qml): the agent reads it with a repository of its own (ServiceLogRepository in ACC), no plugin
	of the service is loaded. The log of a service without them (built before them or without a SQLite log) is read
	with the ServiceLog plugin of the service (m_pluginMap).
*/
class CServiceLog
{
protected:
	/**
		SQLite log of a service as its settings resources give it. The result is kept for the service until its
		binary changes: SettingsConfigurator.qml is run in a QML engine of its own for it.
		Call it with m_pluginMapMutex locked.
		\return	false if the settings resources do not give the log (the log is read with the plugin then); a broken
				archive or SettingsConfigurator.qml gives also \a errorMessage.
	*/
	bool FindServiceLogFile(const QByteArray& serviceId, const QString& servicePath, QString& logFilePath, QString& errorMessage) const;

	/**
		Message collection of the SQLite log \a logFilePath of a service, created by \a logRepositoryFactory
		(ServiceLogRepository in ACC: its DatabaseFile is set to the log file before its database is opened).
		\return	invalid if the file does not exist yet (the service has not written its log: the database engine is
				not let create it, \a errorMessage stays empty) or on a failure (with \a errorMessage).
	*/
	static istd::TUniqueInterfacePtr<imtbase::IObjectCollection> CreateLogRepository(
				const icomp::TFactoryMember<imtbase::IObjectCollection>& logRepositoryFactory,
				const QString& logFilePath,
				QString& errorMessage);

	class PluginManager: public imtbase::TPluginManager<
				imtservice::IObjectCollectionPlugin,
				IMT_CREATE_PLUGIN_FUNCTION(ServiceLog),
				IMT_DESTROY_PLUGIN_FUNCTION(ServiceLog)>
	{
	public:
		PluginManager(
					const QByteArray& createMethodName,
					const QByteArray& destroyMethodName,
					imtbase::IPluginStatusMonitor* pluginStatusMonitorPtr)
		{
			m_createMethodName = createMethodName;
			m_destroyMethodName = destroyMethodName;
			m_pluginStatusMonitorPtr = pluginStatusMonitorPtr;
		}
	};

	typedef QMap<QByteArray, istd::TDelPtr<PluginManager>> PluginMap;
	mutable PluginMap m_pluginMap;

	// Results of FindServiceLogFile(): service id -> (binary of the service, log file; empty: no log in the settings resources)
	mutable QMap<QByteArray, QPair<QString, QString>> m_serviceLogFiles;

	// Guards 'm_pluginMap' and 'm_serviceLogFiles': GraphQL requests are dispatched across a worker-thread pool
	// (see imthttp::CWorkerManagerComp, default ThreadsLimit=5), so concurrent 'GetServiceLog'
	// requests can call into the same component instance from different threads at once.
	mutable QMutex m_pluginMapMutex;
};


} // namespace agentgql


