// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// ACF includes

// ImtCore includes
// #include <imtbase/IObjectCollection.h>
#include <imtservergql/CObjectCollectionChangeNotifierComp.h>

// Agentino includes
#include <agentinodata/CServiceCompositeInfoComp.h>
#include <agentinogql/IServiceVersionInstallationTracker.h>


namespace agentinogql
{


/**
	Publishes OnServiceStatusChanged for the services of the status collection. A service a version is
	being installed on (InstallationTracker) is published as UPDATING: the clients do not allow to start,
	stop, rename or delete it. A start or an end of an installation republishes the statuses.
*/
class CServiceStatusCollectionSubscriberControllerComp: public imtservergql::CObjectCollectionChangeNotifierComp
{
public:
	typedef imtservergql::CObjectCollectionChangeNotifierComp BaseClass;

	I_BEGIN_COMPONENT(CServiceStatusCollectionSubscriberControllerComp);
		I_ASSIGN(m_serviceCompositeInfoCompPtr, "ServiceCompositeInfo", "Service composite info", true, "ServiceCompositeInfo");
		I_ASSIGN(m_installationTrackerCompPtr, "InstallationTracker", "Installations of the versions of the services: a service being updated is published as UPDATING", false, "InstallationTracker");
		I_ASSIGN_TO(m_installationTrackerModelCompPtr, m_installationTrackerCompPtr, false);
	I_END_COMPONENT;

protected:
	// reimplemented (icomp::CComponentBase)
	virtual void OnComponentCreated() override;
	virtual void OnComponentDestroyed() override;

	// reimplemented (imod::CSingleModelObserverBase)
	virtual void OnUpdate(const istd::IChangeable::ChangeSet& changeSet) override;
	
private:
	class InstallationTrackerObserver: public imod::CSingleModelObserverBase
	{
	public:
		explicit InstallationTrackerObserver(CServiceStatusCollectionSubscriberControllerComp& parent): m_parent(parent){}

	protected:
		// reimplemented (imod::CSingleModelObserverBase)
		virtual void OnUpdate(const istd::IChangeable::ChangeSet& changeSet) override
		{
			m_parent.OnInstallationTrackerUpdate(changeSet);
		}

	private:
		CServiceStatusCollectionSubscriberControllerComp& m_parent;
	};

	/**
		A service started or ended being updated: the statuses of all services are published again.
	*/
	void OnInstallationTrackerUpdate(const istd::IChangeable::ChangeSet& changeSet);

	void PublishAllServiceStatuses();

	// Build and publish the OnServiceStatusChanged payload (status + dependencyStatus) for a
	// single service. Called for every service on any status-collection change so a coalesced
	// batch notification cannot drop all-but-one of them.
	void PublishServiceStatus(const QByteArray& serviceId);

	QString GetDependencyStatus(agentinodata::IServiceCompositeInfo::StateOfRequiredServices status) const;

private:
	I_REF(agentinodata::IServiceCompositeInfo, m_serviceCompositeInfoCompPtr);
	I_REF(IServiceVersionInstallationTracker, m_installationTrackerCompPtr);
	I_REF(imod::IModel, m_installationTrackerModelCompPtr);

	InstallationTrackerObserver m_installationTrackerObserver{*this};

};


} // namespace agentinogql


