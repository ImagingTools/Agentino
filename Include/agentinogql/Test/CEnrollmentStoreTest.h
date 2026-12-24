// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// Qt includes
#include <QtCore/QObject>
#include <QtTest/QtTest>

// ACF includes
#include <itest/CStandardTestExecutor.h>


/**
	Tests of the enrollment store with two computers reporting the same agent id (CEnrollmentStoreComp), and of reading
	the enrollment records of older versions (CAgentEnrollmentRecord).
*/
class CEnrollmentStoreTest: public QObject
{
	Q_OBJECT
private slots:
	void FirstContactTest();
	void OtherInstallationIsConflictTest();
	void RenamedComputerTest();
	void MixedRecordOfOlderServerTest();
	void CopyConnectsFirstTest();
	void OlderAgentsTest();
	void OlderAgentAgainstBoundRecordTest();
	void ProtectionFailureOfAgentTest();
	void RenamedOlderAgentIsAcceptedByOperatorTest();
	void ReconnectRequestTest();
	void RecordRoundTripTest();
	void RecordOfOlderVersionTest();
};
