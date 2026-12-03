// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// Qt includes
#include <QtCore/QObject>
#include <QtTest/QtTest>

// ACF includes
#include <itest/CStandardTestExecutor.h>


/**
	Tests of CServiceVersionFileSystemComp: the folders of the versions are chosen in the version repository when the host
	of its server is set, otherwise on the file system of the server; the choice follows the settings.
*/
class CServiceVersionFileSystemTest: public QObject
{
	Q_OBJECT
private slots:
	void ServerFileSystemWithoutRepositoryTest();
	void RepositoryWithItsHostTest();
	void ChoiceFollowsSettingsTest();
	void ErrorOfChosenFileSystemTest();
};
