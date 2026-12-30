// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// Qt includes
#include <QtCore/QObject>
#include <QtTest/QtTest>

// ACF includes
#include <itest/CStandardTestExecutor.h>


/**
	Tests of CRemoteDesktopIceServersComp: the TURN credentials are those of the TURN REST API of
	coturn; the servers of the settings are read with their kinds, fixed credentials and query, a
	TURN server without credentials and what is no server are left out with a reason that shows no
	password.
*/
class CRemoteDesktopIceServersTest: public QObject
{
	Q_OBJECT
private slots:
	void TurnCredentialsTest_data();
	void TurnCredentialsTest();
	void ParseServersTest();
	void LeftOutServersTest_data();
	void LeftOutServersTest();
};


