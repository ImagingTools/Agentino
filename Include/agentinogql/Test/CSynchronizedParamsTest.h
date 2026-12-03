// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// Qt includes
#include <QtCore/QObject>
#include <QtTest/QtTest>

// ACF includes
#include <itest/CStandardTestExecutor.h>


/**
	Tests of the copies of the settings for the worker threads of the server (CSynchronizedTextParamComp,
	CSynchronizedServerConnectionComp): a copy follows its source, is read-only and can be read while the source changes.
*/
class CSynchronizedParamsTest: public QObject
{
	Q_OBJECT
private slots:
	void TextCopyFollowsSourceTest();
	void TextCopyIsReadOnlyTest();
	void TextCopyReadInOtherThreadsTest();
	void ServerConnectionCopyFollowsSourceTest();
	void ServerConnectionCopyIsReadOnlyTest();
};
