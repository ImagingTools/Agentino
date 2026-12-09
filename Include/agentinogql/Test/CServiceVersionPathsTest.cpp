// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#include "CServiceVersionPathsTest.h"


// Qt includes
#include <QtCore/QDir>

// Agentino includes
#include <agentinogql/CServiceVersionPaths.h>


// private slots

void CServiceVersionPathsTest::DisplayPathTest_data()
{
	QTest::addColumn<QString>("path");
	QTest::addColumn<QString>("displayPath");

	// On a Windows server QDir::toNativeSeparators turns '/' into '\'; elsewhere it changes nothing
	QTest::newRow("repository") << QStringLiteral("/Releases/Windows/Puma/1.0.0") << QStringLiteral("/Releases/Windows/Puma/1.0.0");
	QTest::newRow("repository root") << QStringLiteral("/") << QStringLiteral("/");
	QTest::newRow("disk with a drive letter") << QStringLiteral("C:/Versions/Puma/1.0.0") << QDir::toNativeSeparators(QStringLiteral("C:/Versions/Puma/1.0.0"));
	QTest::newRow("drive root") << QStringLiteral("D:/") << QDir::toNativeSeparators(QStringLiteral("D:/"));
	QTest::newRow("UNC") << QStringLiteral("//server/share/Puma") << QDir::toNativeSeparators(QStringLiteral("//server/share/Puma"));
	QTest::newRow("empty") << QString() << QString();
}


void CServiceVersionPathsTest::DisplayPathTest()
{
	QFETCH(QString, path);
	QFETCH(QString, displayPath);

	QCOMPARE(agentinogql::CServiceVersionPaths::GetDisplayPath(path), displayPath);
}


void CServiceVersionPathsTest::PathInsideFolderTest_data()
{
	QTest::addColumn<QString>("path");
	QTest::addColumn<QString>("folder");
	QTest::addColumn<bool>("isInside");

	QTest::newRow("version in the repository") << QStringLiteral("/Releases/Windows/Puma/1.0.0") << QStringLiteral("/Releases/Windows/Puma") << true;
	QTest::newRow("deeper") << QStringLiteral("/Releases/Windows/Puma/2024/1.0.0") << QStringLiteral("/Releases/Windows/Puma") << true;
	QTest::newRow("folder with a trailing separator") << QStringLiteral("/Releases/Windows/Puma/1.0.0") << QStringLiteral("/Releases/Windows/Puma/") << true;
	QTest::newRow("the folder itself") << QStringLiteral("/Releases/Windows/Puma") << QStringLiteral("/Releases/Windows/Puma") << false;
	QTest::newRow("name with the folder as its start") << QStringLiteral("/Releases/Windows/Puma2/1.0.0") << QStringLiteral("/Releases/Windows/Puma") << false;
	QTest::newRow("another letter case") << QStringLiteral("/Releases/windows/Puma/1.0.0") << QStringLiteral("/Releases/Windows/Puma") << false;
	QTest::newRow("another letter case on the disk") << QStringLiteral("c:/versions/puma/1.0.0") << QStringLiteral("C:/Versions/Puma") << false;
	QTest::newRow("repository root") << QStringLiteral("/Releases") << QStringLiteral("/") << true;
	QTest::newRow("drive root") << QStringLiteral("C:/Puma") << QStringLiteral("C:/") << true;
	QTest::newRow("outside") << QStringLiteral("/Archive/1.0.0") << QStringLiteral("/Releases/Windows/Puma") << false;
	QTest::newRow("no folder") << QStringLiteral("/Releases/1.0.0") << QString() << false;
}


void CServiceVersionPathsTest::PathInsideFolderTest()
{
	QFETCH(QString, path);
	QFETCH(QString, folder);
	QFETCH(bool, isInside);

	QCOMPARE(agentinogql::CServiceVersionPaths::IsPathInsideFolder(path, folder), isInside);
}


void CServiceVersionPathsTest::ParentPathTest_data()
{
	QTest::addColumn<QString>("path");
	QTest::addColumn<QString>("parentPath");

	QTest::newRow("folder") << QStringLiteral("/Releases/Windows/Puma") << QStringLiteral("/Releases/Windows");
	QTest::newRow("top level") << QStringLiteral("/Releases") << QStringLiteral("/");
	QTest::newRow("trailing separator") << QStringLiteral("/Releases/Windows/") << QStringLiteral("/Releases");
	QTest::newRow("root") << QStringLiteral("/") << QString();
	QTest::newRow("name only") << QStringLiteral("Releases") << QString();
	QTest::newRow("empty") << QString() << QString();
}


void CServiceVersionPathsTest::ParentPathTest()
{
	QFETCH(QString, path);
	QFETCH(QString, parentPath);

	QCOMPARE(agentinogql::CServiceVersionPaths::GetParentPath(path), parentPath);
}


I_ADD_TEST(CServiceVersionPathsTest);


