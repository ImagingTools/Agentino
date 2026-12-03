// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#include <agentinogql/CVersionRepositorySettingsControllerComp.h>
#include <GeneratedFiles/agentinosdl/SDL/1.0/CPP/VersionRepository.h>


// Qt includes
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>

// ACF includes
#include <iprm/CIdParam.h>
#include <iprm/CParamsSet.h>

// ImtCore includes
#include <imtgql/CGqlRequest.h>


namespace agentinogql
{


// protected methods

// reimplemented (sdl::V1_0::agentino::CVersionRepositoryGqlHandlerCompBase)

sdl::V1_0::imtbase::CParamsSet CVersionRepositorySettingsControllerComp::OnGetVersionRepositorySettings(
			const sdl::V1_0::agentino::CGetVersionRepositorySettingsGqlRequest& /*getVersionRepositorySettingsRequest*/,
			const ::imtgql::CGqlRequest& gqlRequest,
			QString& errorMessage) const
{
	sdl::V1_0::imtbase::CParamsSet payload;

	if (!m_settingsCompPtr.IsValid() || !m_representationControllerCompPtr.IsValid()){
		errorMessage = QStringLiteral("Unable to get the settings of the version repository. Error: Component references 'Settings' or 'RepresentationController' were not set");
		SendErrorMessage(0, errorMessage, "CVersionRepositorySettingsControllerComp");

		return payload;
	}

	// The names and the descriptions of the parameters are translated to the language of the request
	iprm::CIdParam languageParam;
	const imtgql::IGqlContext* gqlContextPtr = gqlRequest.GetRequestContext();
	if (gqlContextPtr != nullptr){
		languageParam.SetId(gqlContextPtr->GetLanguageId());
	}

	iprm::CParamsSet representationParams;
	representationParams.SetEditableParameter("LanguageParam", &languageParam);

	QJsonObject representation;
	bool isRepresented = false;
	{
		QMutexLocker locker(&m_settingsMutex);

		isRepresented = m_representationControllerCompPtr->GetRepresentationFromDataModel(*m_settingsCompPtr, representation, &representationParams);
	}

	if (!isRepresented || !payload.ReadFromJsonObject(representation)){
		errorMessage = QStringLiteral("Unable to get the settings of the version repository. Error: The settings cannot be represented");
		SendErrorMessage(0, errorMessage, "CVersionRepositorySettingsControllerComp");

		return {};
	}

	return payload;
}


sdl::V1_0::agentino::CSetVersionRepositorySettingsPayload CVersionRepositorySettingsControllerComp::OnSetVersionRepositorySettings(
			const sdl::V1_0::agentino::CSetVersionRepositorySettingsGqlRequest& setVersionRepositorySettingsRequest,
			const ::imtgql::CGqlRequest& gqlRequest,
			QString& errorMessage) const
{
	sdl::V1_0::agentino::CSetVersionRepositorySettingsPayload payload;
	payload.ok = false;

	if (!m_settingsCompPtr.IsValid() || !m_representationControllerCompPtr.IsValid()){
		errorMessage = QStringLiteral("Unable to set the settings of the version repository. Error: Component references 'Settings' or 'RepresentationController' were not set");
		SendErrorMessage(0, errorMessage, "CVersionRepositorySettingsControllerComp");

		return payload;
	}

	const sdl::V1_0::agentino::SetVersionRepositorySettingsRequestArguments& arguments = setVersionRepositorySettingsRequest.GetRequestedArguments();

	QString settings;
	if (arguments.input.has_value() && arguments.input->settings.has_value()){
		settings = *arguments.input->settings;
	}

	QJsonParseError parseError;
	const QJsonDocument document = QJsonDocument::fromJson(settings.toUtf8(), &parseError);
	if (parseError.error != QJsonParseError::NoError || !document.isObject()){
		errorMessage = QStringLiteral("Unable to set the settings of the version repository. Error: The settings are not a JSON object");
		SendErrorMessage(0, errorMessage, "CVersionRepositorySettingsControllerComp");

		return payload;
	}

	bool isSet = false;
	{
		QMutexLocker locker(&m_settingsMutex);

		isSet = m_representationControllerCompPtr->GetDataModelFromRepresentation(document.object(), *m_settingsCompPtr);
	}

	if (!isSet){
		errorMessage = QStringLiteral("Unable to set the settings of the version repository. Error: The settings do not match the parameters of the repository");
		SendErrorMessage(0, errorMessage, "CVersionRepositorySettingsControllerComp");

		return payload;
	}

	SendInfoMessage(
				0,
				QStringLiteral("The settings of the version repository were changed by the user '%1'").arg(QString::fromUtf8(GetUserId(gqlRequest))),
				"CVersionRepositorySettingsControllerComp");

	payload.ok = true;

	return payload;
}


} // namespace agentinogql


