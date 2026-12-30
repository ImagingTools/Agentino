// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#include <agentinogql/CAgentinoGqlRemoteRepresentationControllerComp.h>


// ImtCore includes
#include <imtservergql/imtservergql.h>


namespace agentinogql
{


// public methods

// reimplemented (imtgql::IGqlRequestHandler)
QJsonObject CAgentinoGqlRemoteRepresentationControllerComp::CreateResponse(const imtgql::CGqlRequest& gqlRequest, QString& errorMessage) const
{
	QString refusalReason;
	if (!imtservergql::CheckRequestPermissions(
				gqlRequest,
				m_commandPermissionsCompPtr.GetPtr(),
				m_permissionCheckerCompPtr.GetPtr(),
				true,
				refusalReason)){
		const QString commandId = QString::fromUtf8(gqlRequest.GetCommandId());
		errorMessage = QStringLiteral("Invalid permissions for the command '%1'").arg(commandId);
		SendWarningMessage(0, QStringLiteral("Command '%1' refused: %2").arg(commandId, refusalReason));

		return QJsonObject();
	}

	return BaseClass::CreateResponse(gqlRequest, errorMessage);
}


// protected methods

// reimplemented (imtgql::IGqlRequestHandler)
bool CAgentinoGqlRemoteRepresentationControllerComp::IsRequestSupported(const imtgql::CGqlRequest& gqlRequest) const
{
	bool retVal = BaseClass::IsRequestSupported(gqlRequest);
	if (retVal){
		QByteArray agentId = gqlRequest.GetHeader("clientid");

		if (!agentId.isEmpty()){
			return true;
		}
	}

	return false;
}


} // namespace agentinogql


