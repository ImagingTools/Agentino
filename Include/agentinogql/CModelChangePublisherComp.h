// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// ACF includes
#include <imod/IModel.h>
#include <imod/CSingleModelObserverBase.h>

// ImtCore includes
#include <imtservergql/CGqlPublisherCompBase.h>


namespace agentinogql
{


/**
	Tells the subscribers (CommandIds) that the observed model has changed; the message carries no data,
	the subscriber asks for the new state itself.

	Unlike imtservergql::CModelChangeNotifierComp the subscribers are told through PublishData, under the
	mutex of the subscriptions: the model may change on any thread (e.g. the new versions of the services
	are found on a thread of their own) while a connection of a subscriber is closed on another one.
*/
class CModelChangePublisherComp:
			public imtservergql::CGqlPublisherCompBase,
			protected imod::CSingleModelObserverBase
{
public:
	typedef imtservergql::CGqlPublisherCompBase BaseClass;

	I_BEGIN_COMPONENT(CModelChangePublisherComp);
		I_ASSIGN(m_modelCompPtr, "Model", "Observed model: the subscribers are told about each of its changes", true, "Model");
	I_END_COMPONENT;

protected:
	// reimplemented (icomp::CComponentBase)
	virtual void OnComponentCreated() override;
	virtual void OnComponentDestroyed() override;

	// reimplemented (imod::CSingleModelObserverBase)
	virtual void OnUpdate(const istd::IChangeable::ChangeSet& changeSet) override;

private:
	I_REF(imod::IModel, m_modelCompPtr);
};


} // namespace agentinogql


