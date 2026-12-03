// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// Qt includes
#include <QtCore/QObject>
#include <QtTest/QtTest>

// ACF includes
#include <itest/CStandardTestExecutor.h>


/**
	Tests of CServiceVersionPaths: a path of the version repository is shown as it is, a path of the disk of a Windows
	server with its separators; a folder is inside another one by whole segments and with the letter case; the folder
	of a path of the repository is found by '/'.
*/
class CServiceVersionPathsTest: public QObject
{
	Q_OBJECT
private slots:
	void DisplayPathTest_data();
	void DisplayPathTest();
	void PathInsideFolderTest_data();
	void PathInsideFolderTest();
	void ParentPathTest_data();
	void ParentPathTest();
};
