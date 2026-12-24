// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// Qt includes
#include <QtCore/QObject>
#include <QtTest/QtTest>

// ACF includes
#include <itest/CStandardTestExecutor.h>


/**
	Tests of the agent id bound to the computer (CMachineBinding, CAgentIdentityComp).
*/
class CAgentIdentityTest: public QObject
{
	Q_OBJECT
private slots:
	void init();

	void ProtectedBindingTest();
	void MachineIdBindingTest();
	void BindingOfOtherPlatformTest();
	void EmptyIdTest();
	void SettingsOfOlderVersionTest();
	void RestartTest();
	void CopiedSettingsTest();
	void IdChangedByHandTest();
	void ProtectionFailureTest();
	void RenewIdentityTest();
	void SystemProtectorTest();
};
