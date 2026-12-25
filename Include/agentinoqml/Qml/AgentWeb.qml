import QtQuick 2.0
import Acf 1.0
import com.imtcore.imtqml 1.0

Window {
	id: window;

	anchors.fill: parent;
	title: qsTr("Agentino agent")

	Component {
		id: topRightPanelDecoratorComp;
		AgentTopRightPanelDecorator {}
	}

	AgentinoMain {
		id: application;

		anchors.fill: parent;

		serverReady: true
		// The agent's local ports serve no one before the login, sign up included:
		// its users are created by the administrator
		canRegisterUser: false

		Component.onCompleted: {
			designProvider.setDesignSchema("Light");

			Style.topRightPanelDecorator = topRightPanelDecoratorComp;
		}

		function getServerUrl(){
			return context.location;
		}
	}
}
