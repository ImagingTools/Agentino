// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#include <agentinogql/CSecretParamRepresentationControllerComp.h>
#include <GeneratedFiles/imtbasesdl/SDL/1.0/CPP/Settings.h>


// ImtCore includes
#include <imtcrypt/CSecretParamComp.h>


namespace agentinogql
{


// protected methods

// reimplemented (imtserverapp::CTextParamRepresentationControllerComp)

bool CSecretParamRepresentationControllerComp::IsModelSupported(const istd::IChangeable& dataModel) const
{
	return dynamic_cast<const imtcrypt::CSecretParamComp*>(&dataModel) != nullptr;
}


} // namespace agentinogql


