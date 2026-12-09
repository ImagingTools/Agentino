import QtQuick 2.0
import Acf 1.0
import com.imtcore.imtqml 1.0
import imtguigql 1.0
import imtgui 1.0
import imtbaseImtBaseTypesSdl 1.0
import agentinoVersionRepositorySdl 1.0

// The settings of the repository the versions of the services are chosen in: the page "Version repository" of the settings
// dialog. The server, the login and the password come from GetVersionRepositorySettings and go back with
// SetVersionRepositorySettings (Sdl/agentino/1.0/VersionRepository.sdl).
ParamsSetController {
	id: root

	signal settingsReceived()
	signal settingsSaved()
	signal settingsSaveFailed()

	// The page is registered for the signed-in user. The settings that come after it is removed (an answer to the
	// request of the user who has signed out) are dropped: the password does not stay in the client.
	property bool active: false

	function getSettings(){
		getSettingsQuery.send()
	}

	function saveParam(){
		setSettingsQuery.send()
	}

	property GqlSdlRequestSender getSettingsQuery: GqlSdlRequestSender {
		gqlCommandId: AgentinoVersionRepositorySdlCommandIds.s_getVersionRepositorySettings

		sdlObjectComp: Component {
			ParamsSet {
				onFinished: {
					if (!root.active){
						return
					}

					root.createParamFromJson(this.toJson())
					root.settingsReceived()
				}
			}
		}
	}

	property GqlSdlRequestSender setSettingsQuery: GqlSdlRequestSender {
		requestType: 1
		gqlCommandId: AgentinoVersionRepositorySdlCommandIds.s_setVersionRepositorySettings

		inputObjectComp: Component {
			SetVersionRepositorySettingsInput {
				m_settings: root.paramModel.toJson()
			}
		}

		sdlObjectComp: Component {
			SetVersionRepositorySettingsPayload {
				onFinished: {
					if (m_ok){
						root.settingsSaved()
					}
					else{
						root.settingsSaveFailed()
					}
				}
			}
		}
	}
}
