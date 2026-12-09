// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// ImtCore includes
#include <imtserverapp/CPasswordParamRepresentationControllerComp.h>


namespace agentinogql
{


/**
	Representation of a secret parameter (imtcrypt::CSecretParamComp) as a password: the web client shows it hidden
	and sends it back changed or not.

	The base controller takes any text parameter, and a set of parameters takes the first controller that supports
	a parameter: with a login next to the password both would be shown the same way. This one takes the secret
	parameters only, so in a list of controllers it goes before the controller of the text parameters.
*/
class CSecretParamRepresentationControllerComp: public imtserverapp::CPasswordParamRepresentationControllerComp
{
public:
	typedef imtserverapp::CPasswordParamRepresentationControllerComp BaseClass;

	I_BEGIN_COMPONENT(CSecretParamRepresentationControllerComp)
		I_REGISTER_INTERFACE(imtserverapp::IJsonRepresentationController);
	I_END_COMPONENT;

protected:
	// reimplemented (imtserverapp::CTextParamRepresentationControllerComp)
	virtual bool IsModelSupported(const istd::IChangeable& dataModel) const override;
};


} // namespace agentinogql
