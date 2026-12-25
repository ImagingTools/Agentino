// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#include <agentgql/CServiceLog.h>


// Qt includes
#include <QtCore/QFileInfo>

// ACF includes
#include <ifile/IFileNameParam.h>

// Agentino includes
#include <agentgql/CSettingsConfiguratorQml.h>


namespace agentgql
{


// protected methods

bool CServiceLog::FindServiceLogFile(const QByteArray& serviceId, const QString& servicePath, QString& logFilePath, QString& errorMessage) const
{
	logFilePath.clear();
	errorMessage.clear();

	auto foundIt = m_serviceLogFiles.constFind(serviceId);
	if (foundIt != m_serviceLogFiles.constEnd() && foundIt->first == servicePath){
		logFilePath = foundIt->second;

		return !logFilePath.isEmpty();
	}

	QByteArray qmlContent;
	if (CSettingsConfiguratorQml::ReadForService(servicePath, qmlContent, errorMessage)){
		CSettingsConfiguratorQml configurator;
		if (configurator.Load(qmlContent, servicePath, errorMessage)){
			logFilePath = configurator.GetServiceLogPath(servicePath);
		}
	}

	m_serviceLogFiles.insert(serviceId, qMakePair(servicePath, logFilePath));

	return !logFilePath.isEmpty();
}


// protected static methods

istd::TUniqueInterfacePtr<imtbase::IObjectCollection> CServiceLog::CreateLogRepository(
			const icomp::TFactoryMember<imtbase::IObjectCollection>& logRepositoryFactory,
			const QString& logFilePath,
			QString& errorMessage)
{
	errorMessage.clear();

	// The database engine would create a missing file: the log is read once the service has written it
	if (!QFileInfo(logFilePath).isFile()){
		return istd::TUniqueInterfacePtr<imtbase::IObjectCollection>();
	}

	if (!logRepositoryFactory.IsValid()){
		errorMessage = QStringLiteral("The agent has no repository for the logs of the services (ServiceLogRepositoryFactory)");

		return istd::TUniqueInterfacePtr<imtbase::IObjectCollection>();
	}

	icomp::IComponentUniquePtr componentPtr = logRepositoryFactory.CreateComponent();
	ifile::IFileNameParam* databaseFilePtr = (componentPtr != nullptr)
				? static_cast<ifile::IFileNameParam*>(componentPtr->GetInterface(istd::CClassInfo::GetInfo<ifile::IFileNameParam>(), "DatabaseFile"))
				: nullptr;
	if (databaseFilePtr == nullptr){
		errorMessage = QStringLiteral("The repository for the logs of the services (ServiceLogRepositoryFactory) has no file DatabaseFile");

		return istd::TUniqueInterfacePtr<imtbase::IObjectCollection>();
	}

	// Before the collection is created: its database engine opens the file when it is created
	databaseFilePtr->SetPath(logFilePath);

	imtbase::IObjectCollection* collectionPtr = logRepositoryFactory.ExtractInterface(componentPtr.get());
	if (collectionPtr == nullptr){
		errorMessage = QStringLiteral("The repository for the logs of the services (ServiceLogRepositoryFactory) has no message collection");

		return istd::TUniqueInterfacePtr<imtbase::IObjectCollection>();
	}

	return istd::TUniqueInterfacePtr<imtbase::IObjectCollection>(componentPtr.release(), collectionPtr);
}


} // namespace agentgql


