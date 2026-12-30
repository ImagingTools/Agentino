// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once

// ImtCore includes
#include <imtauth/IPermissionChecker.h>
#include <imtserverapp/ICommandPermissionsProvider.h>
#include <imtclientgql/CGqlRemoteRepresentationControllerCompBase.h>


namespace agentinogql
{


/**
	Forwards the requests carrying the agent id (header "clientid") to that agent.
	With CommandPermissions set, the caller must be logged in and hold the permissions of the command,
	and a command without declared permissions is refused; without it every caller is forwarded.
*/
class CAgentinoGqlRemoteRepresentationControllerComp: public imtclientgql::CGqlRemoteRepresentationControllerCompBase
{
public:
	typedef imtclientgql::CGqlRemoteRepresentationControllerCompBase BaseClass;

	I_BEGIN_COMPONENT(CAgentinoGqlRemoteRepresentationControllerComp)
		I_ASSIGN(m_commandPermissionsCompPtr, "CommandPermissions", "Permissions of the forwarded commands", false, "CommandPermissions");
		I_ASSIGN(m_permissionCheckerCompPtr, "PermissionChecker", "Checker of the permissions", false, "PermissionChecker");
	I_END_COMPONENT;

	// reimplemented (imtgql::IGqlRequestHandler)
	virtual QJsonObject CreateResponse(const imtgql::CGqlRequest& gqlRequest, QString& errorMessage) const override;

protected:
	// reimplemented (imtgql::IGqlRequestHandler)
	virtual bool IsRequestSupported(const imtgql::CGqlRequest& gqlRequest) const override;

protected:
	I_REF(imtserverapp::ICommandPermissionsProvider, m_commandPermissionsCompPtr);
	I_REF(imtauth::IPermissionChecker, m_permissionCheckerCompPtr);
};


} // namespace agentinogql


