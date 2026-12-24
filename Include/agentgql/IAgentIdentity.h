// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// Qt includes
#include <QtCore/QString>

// ACF includes
#include <istd/IPolymorphic.h>


namespace agentgql
{


/**
	Identity of this agent installation. The agent id itself is read through iprm::ITextParam of the same component.
*/
class IAgentIdentity: virtual public istd::IPolymorphic
{
public:
	/**
		Random id of this installation, created together with its machine binding. The server compares it to tell two
		computers with the same agent id apart.
		\return Empty string if the binding to this machine could not be checked or created.
	*/
	virtual QString GetInstallationId() const = 0;

	/**
		Replaces the agent id by a new one, after the server reported that another computer uses the current one.
		Done once per run of the agent only, so that a server that always reports a conflict causes no endless renewal.
		\return \c true if the id was replaced.
	*/
	virtual bool RenewIdentity(const QString& reason) = 0;
};


} // namespace agentgql
