// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#include <agentinogql/CModelChangePublisherComp.h>


namespace agentinogql
{


// protected methods

// reimplemented (icomp::CComponentBase)

void CModelChangePublisherComp::OnComponentCreated()
{
	BaseClass::OnComponentCreated();

	if (m_modelCompPtr.IsValid()){
		m_modelCompPtr->AttachObserver(this);
	}
}


void CModelChangePublisherComp::OnComponentDestroyed()
{
	EnsureModelDetached();

	BaseClass::OnComponentDestroyed();
}


// reimplemented (imod::CSingleModelObserverBase)

void CModelChangePublisherComp::OnUpdate(const istd::IChangeable::ChangeSet& /*changeSet*/)
{
	for (int index = 0; index < m_commandIdsAttrPtr.GetCount(); ++index){
		PublishData(m_commandIdsAttrPtr[index], QByteArrayLiteral("{}"));
	}
}


} // namespace agentinogql


