// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#include <agentinogql/CServiceCollectionSubscriberControllerComp.h>


// Qt includes
#include <QtCore/QMutexLocker>

// ImtCore includes
#include <imtrest/IProtocolEngine.h>

// Agentino includes
#include <agentinodata/IServiceManager.h>


namespace agentinogql
{


// protected methods

// reimplemented (icomp::CComponentBase)

void CServiceCollectionSubscriberControllerComp::OnComponentCreated()
{
	BaseClass::OnComponentCreated();

	if (m_serviceManagerModelCompPtr.IsValid()){
		m_serviceManagerModelCompPtr->AttachObserver(&m_serviceManagerObserver);
	}
}


void CServiceCollectionSubscriberControllerComp::OnComponentDestroyed()
{
	m_serviceManagerObserver.EnsureModelDetached();

	BaseClass::OnComponentDestroyed();
}


// reimplemented (imod::CSingleModelObserverBase)

void CServiceCollectionSubscriberControllerComp::OnUpdate(const istd::IChangeable::ChangeSet& changeSet)
{
	// The 'ObjectCollection' (the agent collection) has no changes of the services of its own; a model that has
	// them may still be given as it.
	PublishServiceChange(changeSet);
}


// private methods

void CServiceCollectionSubscriberControllerComp::PublishServiceChange(const istd::IChangeable::ChangeSet& changeSet)
{
	if (!m_requestManagerCompPtr.IsValid()){
		return;
	}

	if (
			!changeSet.Contains(agentinodata::IServiceManager::CF_SERVICE_ADDED) &&
			!changeSet.Contains(agentinodata::IServiceManager::CF_SERVICE_UPDATED) &&
			!changeSet.Contains(agentinodata::IServiceManager::CF_SERVICE_REMOVED)){
		return;
	}

	const QByteArray agentId = changeSet.GetChangeInfo("agentid").toByteArray();
	const QByteArray serviceId = changeSet.GetChangeInfo("serviceid").toByteArray();

	// The subscribers are read under the mutex of the publisher: a request of a closed connection is unregistered
	// under it before it is deleted (see CGqlPublisherCompBase::PublishDataFiltered).
	QMutexLocker locker(&m_mutex);

	for (const RequestNetworks& requestNetworks: m_registeredSubscribers){
		for (auto iter = requestNetworks.networkRequests.constBegin(); iter != requestNetworks.networkRequests.constEnd(); ++iter){
			const QByteArray& subscriptionId = iter.key();

			for (const imtrest::IRequest* networkRequest: iter.value()){
				if (networkRequest == nullptr){
					continue;
				}

				QByteArray body = QString(R"({"type": "data", "id": "%1", "payload": {"data": {"agentid": "%2", "serviceid": "%3"}}})")
							.arg(QString::fromUtf8(subscriptionId))
							.arg(QString::fromUtf8(agentId))
							.arg(QString::fromUtf8(serviceId)).toUtf8();

				QByteArray reponseTypeId = QByteArray("application/json; charset=utf-8");
				const imtrest::IProtocolEngine& engine = networkRequest->GetProtocolEngine();

				imtrest::ConstResponsePtr responsePtr(engine.CreateResponse(*networkRequest, imtrest::IProtocolEngine::SC_OK, body, reponseTypeId).PopInterfacePtr());
				if (responsePtr.IsValid()){
					m_requestManagerCompPtr->SendResponse(networkRequest->GetRequestId(), responsePtr);
				}
			}
		}
	}
}


} // namespace agentinogql


