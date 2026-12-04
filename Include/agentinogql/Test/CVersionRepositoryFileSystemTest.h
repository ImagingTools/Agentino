// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// Qt includes
#include <QtCore/QObject>
#include <QtTest/QtTest>

// ACF includes
#include <itest/CStandardTestExecutor.h>


/**
	Tests of CVersionRepositoryFileSystemComp: after a failure of the remote file system the administrator learns that the
	repository does not answer, did not accept the sign-in, has no such path or returned an error; a success costs no
	other request.
*/
class CVersionRepositoryFileSystemTest: public QObject
{
	Q_OBJECT
private slots:
	void SuccessTest();
	void NoConnectionTest_data();
	void NoConnectionTest();
	void RefusedSignInTest();
	void NotFoundTest();
	void EntryInListingTest();
	void RepositoryErrorTest();
	void ListingErrorTest();
	void ProbeWithoutTokenTest();
};
