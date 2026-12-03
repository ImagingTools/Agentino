// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// Qt includes
#include <QtCore/QMutex>

// ACF includes
#include <iprm/IParamsSet.h>

// ImtCore includes
#include <imtserverapp/IJsonRepresentationController.h>

// Agentino includes
#include <GeneratedFiles/agentinosdl/SDL/1.0/CPP/VersionRepository_fwd.h>


namespace agentinogql
{


/**
	GraphQL surface of the settings of the remote repository the versions of the services are chosen in
	(Sdl/agentino/1.0/VersionRepository.sdl). GetVersionRepositorySettings gives the parameters as the set of a settings
	page (ParamsSet), SetVersionRepositorySettings takes the set back with the changed values: the server of the
	repository, the login and the password of the account of this server there. The representation controller decides
	how each parameter is shown (the password as a password, given out as it is).

	One component serves the requests of all worker threads: a request reads or changes the parameters while no other
	request of this component does.
*/
class CVersionRepositorySettingsControllerComp: public sdl::V1_0::agentino::CVersionRepositoryGqlHandlerCompBase
{
public:
	typedef sdl::V1_0::agentino::CVersionRepositoryGqlHandlerCompBase BaseClass;

	I_BEGIN_COMPONENT(CVersionRepositorySettingsControllerComp);
		I_ASSIGN(m_settingsCompPtr, "Settings", "Parameters of the repository: the server, the login and the password", true, "Settings");
		I_ASSIGN(m_representationControllerCompPtr, "RepresentationController", "Representation of the parameters for the settings page", true, "RepresentationController");
	I_END_COMPONENT;

protected:
	// reimplemented (sdl::V1_0::agentino::CVersionRepositoryGqlHandlerCompBase)
	virtual sdl::V1_0::imtbase::CParamsSet OnGetVersionRepositorySettings(
				const sdl::V1_0::agentino::CGetVersionRepositorySettingsGqlRequest& getVersionRepositorySettingsRequest,
				const ::imtgql::CGqlRequest& gqlRequest,
				QString& errorMessage) const override;
	virtual sdl::V1_0::agentino::CSetVersionRepositorySettingsPayload OnSetVersionRepositorySettings(
				const sdl::V1_0::agentino::CSetVersionRepositorySettingsGqlRequest& setVersionRepositorySettingsRequest,
				const ::imtgql::CGqlRequest& gqlRequest,
				QString& errorMessage) const override;

private:
	I_REF(iprm::IParamsSet, m_settingsCompPtr);
	I_REF(imtserverapp::IJsonRepresentationController, m_representationControllerCompPtr);

	mutable QMutex m_settingsMutex;
};


} // namespace agentinogql
