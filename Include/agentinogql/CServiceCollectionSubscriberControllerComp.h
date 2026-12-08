// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// ACF includes
#include <imod/CSingleModelObserverBase.h>

// ImtCore includes
#include <imtservergql/CObjectCollectionChangeNotifierComp.h>


namespace agentinogql
{


/**
	Publisher of OnServicesCollectionChanged: a service of an agent is added, changed or removed.
	The services of the agents are kept in the mirror of the server (agentinodata::IServiceManager,
	CAgentServiceManagerComp, 'ServiceManager'), not in the agent collection: its changes
	(IServiceManager::CF_SERVICE_ADDED / CF_SERVICE_UPDATED / CF_SERVICE_REMOVED, with the change infos
	"agentid" and "serviceid") are sent to the subscribers. So the pages of the browser (Installations,
	Topology, the service editor) learn about the services an agent reports, e.g. right after it is approved.
*/
class CServiceCollectionSubscriberControllerComp: public imtservergql::CObjectCollectionChangeNotifierComp
{
public:
	typedef imtservergql::CObjectCollectionChangeNotifierComp BaseClass;

	I_BEGIN_COMPONENT(CServiceCollectionSubscriberControllerComp);
		I_ASSIGN(m_serviceManagerModelCompPtr, "ServiceManager", "Mirror of the services of the agents (IServiceManager): its changes are sent to the subscribers", false, "ServiceManager");
	I_END_COMPONENT;

protected:
	// reimplemented (icomp::CComponentBase)
	virtual void OnComponentCreated() override;
	virtual void OnComponentDestroyed() override;

	// reimplemented (imod::CSingleModelObserverBase)
	virtual void OnUpdate(const istd::IChangeable::ChangeSet& changeSet) override;

private:
	/**
		Send a change of the services to the subscribers if it is one.
	*/
	void PublishServiceChange(const istd::IChangeable::ChangeSet& changeSet);

	class ServiceManagerObserver: public imod::CSingleModelObserverBase
	{
	public:
		explicit ServiceManagerObserver(CServiceCollectionSubscriberControllerComp& parent): m_parent(parent){}

	protected:
		// reimplemented (imod::CSingleModelObserverBase)
		virtual void OnUpdate(const istd::IChangeable::ChangeSet& changeSet) override
		{
			m_parent.PublishServiceChange(changeSet);
		}

	private:
		CServiceCollectionSubscriberControllerComp& m_parent;
	};

	ServiceManagerObserver m_serviceManagerObserver{*this};

	I_REF(imod::IModel, m_serviceManagerModelCompPtr);
};


} // namespace agentinogql


