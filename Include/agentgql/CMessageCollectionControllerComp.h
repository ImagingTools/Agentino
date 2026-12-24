// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// Qt includes
#include <QtCore/QJsonObject>

// Agentino includes
#include <agentgql/CServiceLog.h>

// Generated includes
#include <GeneratedFiles/agentinosdl/SDL/1.0/CPP/Services_fwd.h>
#include <imtbasesdl/SDL/1.0/CPP/ImtCollection_fwd.h>


namespace agentgql
{


class CMessageCollectionControllerComp:
									public sdl::V1_0::agentino::CServiceLogCollectionControllerCompBase,
									public CServiceLog
{
public:
	typedef CServiceLogCollectionControllerCompBase BaseClass;

	I_BEGIN_COMPONENT(CMessageCollectionControllerComp);
		I_ASSIGN(m_serviceLogRepositoryFactPtr, "ServiceLogRepositoryFactory", "Repository of the SQLite log of a service its settings resources give (no plugin is loaded for it)", false, "ServiceLogRepository");
	I_END_COMPONENT;

protected:
	// reimplemented (sdl::V1_0::agentino::CServiceLogCollectionControllerCompBase)
	virtual bool CreateRepresentationFromObject(
				const ::imtbase::IObjectCollectionIterator& objectCollectionIterator,
				const sdl::V1_0::agentino::CGetServiceLogGqlRequest& getServiceLogRequest,
				sdl::V1_0::imtbase::CMessageItem& representationObject,
				QString& errorMessage) const override;
	virtual QJsonObject GetObjectListFromRequest(const imtgql::CGqlRequest& gqlRequest, QString& errorMessage) const override;
	// reimplemented (icomp::CComponentBase)
	virtual void OnComponentDestroyed() override;

	virtual istd::TSharedInterfacePtr<imtbase::IObjectCollection> GetMessageCollection(const QByteArray& serviceId, QString& errorMessage) const;

private:
	typedef QMap<QByteArray, istd::TSharedInterfacePtr<imtbase::IObjectCollection>> MessageCollectionMap;
	mutable MessageCollectionMap m_messageCollectionMap;

	I_FACT(imtbase::IObjectCollection, m_serviceLogRepositoryFactPtr);
};


} // namespace agentgql


