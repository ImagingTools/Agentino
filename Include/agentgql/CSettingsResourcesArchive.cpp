// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#include <agentgql/CSettingsResourcesArchive.h>


// Qt includes
#include <QtCore/QDir>
#include <QtCore/QFileInfo>

// QuaZip includes
#include <quazip/quazip.h>
#include <quazip/quazipfile.h>
#include <quazip/quazipfileinfo.h>


namespace agentgql
{


namespace
{


const QString s_archiveSuffix = QStringLiteral(".settingsResources.zip");

// The files of the archive are QML of some ten kilobytes
const qint64 s_maxFileSize = 4 * 1024 * 1024;


} // namespace


const QString CSettingsResourcesArchive::s_settingsConfiguratorFileName = QStringLiteral("SettingsConfigurator.qml");
const QString CSettingsResourcesArchive::s_settingsViewFileName = QStringLiteral("settingsViewMain.qml");


QString CSettingsResourcesArchive::GetArchivePath(const QString& servicePath)
{
	if (servicePath.isEmpty()){
		return QString();
	}

	const QFileInfo serviceFileInfo(servicePath);

	// Not completeBaseName(): a binary name may have dots of its own (on Linux it has no extension)
	QString binaryName = serviceFileInfo.fileName();
	if (binaryName.endsWith(QStringLiteral(".exe"), Qt::CaseInsensitive)){
		binaryName.chop(4);
	}

	return serviceFileInfo.absoluteDir().absoluteFilePath(binaryName + s_archiveSuffix);
}


QDateTime CSettingsResourcesArchive::GetArchiveTime(const QString& servicePath)
{
	const QFileInfo archiveFileInfo(GetArchivePath(servicePath));
	if (!archiveFileInfo.isFile()){
		return QDateTime();
	}

	return archiveFileInfo.lastModified();
}


CSettingsResourcesArchive::ReadResult CSettingsResourcesArchive::ReadFile(
			const QString& servicePath,
			const QString& fileName,
			QByteArray& data,
			QString& errorMessage)
{
	data.clear();

	const QString archivePath = GetArchivePath(servicePath);
	if (archivePath.isEmpty() || !QFileInfo(archivePath).isFile()){
		return RR_NOT_FOUND;
	}

	QuaZip zip(archivePath);
	if (!zip.open(QuaZip::mdUnzip)){
		errorMessage = QStringLiteral("Unable to open '%1' (error %2)").arg(archivePath).arg(zip.getZipError());

		return RR_ERROR;
	}

	// Only the central directory of the archive is read here
	if (!zip.setCurrentFile(fileName, QuaZip::csSensitive)){
		zip.close();

		return RR_NOT_FOUND;
	}

	QuaZipFileInfo64 entryInfo;
	if (zip.getCurrentFileInfo(&entryInfo) && entryInfo.uncompressedSize > quint64(s_maxFileSize)){
		errorMessage = QStringLiteral("The file '%1' in '%2' is too large (%3 bytes)").arg(fileName, archivePath).arg(entryInfo.uncompressedSize);
		zip.close();

		return RR_ERROR;
	}

	// Only this file of the archive is decompressed, in memory
	QuaZipFile file(&zip);
	if (!file.open(QIODevice::ReadOnly)){
		errorMessage = QStringLiteral("Unable to read the file '%1' in '%2' (error %3)").arg(fileName, archivePath).arg(file.getZipError());
		zip.close();

		return RR_ERROR;
	}

	data = file.read(s_maxFileSize + 1);
	file.close();

	// The checksum of the file is checked when it is closed (0: UNZ_OK)
	const int fileError = file.getZipError();
	zip.close();

	if (fileError != 0){
		errorMessage = QStringLiteral("The file '%1' in '%2' is damaged (error %3)").arg(fileName, archivePath).arg(fileError);
		data.clear();

		return RR_ERROR;
	}

	if (data.size() > s_maxFileSize){
		errorMessage = QStringLiteral("The file '%1' in '%2' is too large").arg(fileName, archivePath);
		data.clear();

		return RR_ERROR;
	}

	return RR_FOUND;
}


} // namespace agentgql


