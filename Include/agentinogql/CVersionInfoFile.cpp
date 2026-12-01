// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#include <agentinogql/CVersionInfoFile.h>


// Qt includes
#include <QtCore/QDate>
#include <QtCore/QRegularExpression>

// QuaZip includes
#include <quazip/quazip.h>
#include <quazip/quazipfile.h>
#include <quazip/quazipfileinfo.h>


namespace agentinogql
{


// Largest file read from an archive: the file is a short text.
static const qint64 s_maxFileSize = 1024 * 1024;


// public static methods

QString CVersionInfoFile::GetFileName()
{
	return QStringLiteral("version.info");
}


CVersionInfoFile::ReadResult CVersionInfoFile::ReadFromArchive(
			const QString& archivePath,
			QByteArray& data,
			QString& entryName,
			QString& errorMessage)
{
	data.clear();
	entryName.clear();

	QuaZip zip(archivePath);
	if (!zip.open(QuaZip::mdUnzip)){
		errorMessage = QStringLiteral("Unable to open the archive (error %1)").arg(zip.getZipError());

		return RR_ERROR;
	}

	// The names come from the central directory of the archive: nothing is unpacked here.
	const QString fileName = GetFileName();
	int entryDepth = -1;

	const QStringList entryNames = zip.getFileNameList();
	for (const QString& name : entryNames){
		// Some archivers write "\" as the separator.
		const QString path = QString(name).replace(QLatin1Char('\\'), QLatin1Char('/'));
		if (path.endsWith(QLatin1Char('/'))){
			continue;
		}

		const QString baseName = path.section(QLatin1Char('/'), -1);
		if (baseName.compare(fileName, Qt::CaseInsensitive) != 0){
			continue;
		}

		// The file nearest to the root of the archive (e.g. an archive holding a single folder).
		const int depth = int(path.count(QLatin1Char('/')));
		if (entryDepth < 0 || depth < entryDepth){
			entryName = name;
			entryDepth = depth;
		}
	}

	if (entryName.isEmpty()){
		zip.close();

		return RR_NOT_FOUND;
	}

	if (!zip.setCurrentFile(entryName, QuaZip::csSensitive)){
		errorMessage = QStringLiteral("Unable to find the file '%1' in the archive (error %2)").arg(entryName).arg(zip.getZipError());
		zip.close();

		return RR_ERROR;
	}

	QuaZipFileInfo64 entryInfo;
	if (zip.getCurrentFileInfo(&entryInfo) && entryInfo.uncompressedSize > quint64(s_maxFileSize)){
		errorMessage = QStringLiteral("The file '%1' in the archive is too large (%2 bytes)").arg(entryName).arg(entryInfo.uncompressedSize);
		zip.close();

		return RR_ERROR;
	}

	// Only this entry of the archive is decompressed.
	QuaZipFile file(&zip);
	if (!file.open(QIODevice::ReadOnly)){
		errorMessage = QStringLiteral("Unable to read the file '%1' in the archive (error %2)").arg(entryName).arg(file.getZipError());
		zip.close();

		return RR_ERROR;
	}

	data = file.read(s_maxFileSize + 1);
	file.close();

	// The checksum of the entry is checked when it is closed (0: UNZ_OK).
	const int fileError = file.getZipError();
	zip.close();

	if (fileError != 0){
		errorMessage = QStringLiteral("The file '%1' in the archive is damaged (error %2)").arg(entryName).arg(fileError);
		data.clear();

		return RR_ERROR;
	}

	if (data.size() > s_maxFileSize){
		errorMessage = QStringLiteral("The file '%1' in the archive is too large").arg(entryName);
		data.clear();

		return RR_ERROR;
	}

	return RR_FOUND;
}


// public methods

void CVersionInfoFile::Parse(const QByteArray& data)
{
	*this = CVersionInfoFile();

	QString text = QString::fromUtf8(data);
	if (text.startsWith(QChar(0xFEFF))){
		text.remove(0, 1);
	}

	const QStringList lines = text.split(QRegularExpression(QStringLiteral("\r\n|\r|\n")));

	// Keys before the first section belong to [Version].
	Section section = S_VERSION;

	// A change item may go on in the next indented line.
	bool canContinueChange = false;

	for (int lineIndex = 0; lineIndex < lines.count(); ++lineIndex){
		const QString& rawLine = lines[lineIndex];
		const QString line = rawLine.trimmed();
		const int lineNumber = lineIndex + 1;

		if (line.isEmpty()){
			canContinueChange = false;

			continue;
		}

		if (line.startsWith(QLatin1Char('#')) || line.startsWith(QLatin1Char(';'))){
			continue;
		}

		if (line.startsWith(QLatin1Char('[')) && line.endsWith(QLatin1Char(']'))){
			const QString sectionName = GetNormalizedName(line.mid(1, line.length() - 2));
			if (sectionName == QStringLiteral("version")){
				section = S_VERSION;
			}
			else if (sectionName == QStringLiteral("dependencies") || sectionName == QStringLiteral("requires")){
				section = S_DEPENDENCIES;
			}
			else if (sectionName == QStringLiteral("dependents") || sectionName == QStringLiteral("usedby")){
				section = S_DEPENDENTS;
			}
			else if (sectionName == QStringLiteral("changes") || sectionName == QStringLiteral("changelog")){
				section = S_CHANGES;
			}
			else{
				section = S_UNKNOWN;

				AddWarning(lineNumber, QStringLiteral("unknown section %1").arg(line));
			}

			canContinueChange = false;

			continue;
		}

		switch (section){
		case S_VERSION:
			ParseVersionLine(line, lineNumber);
			break;

		case S_DEPENDENCIES:
			ParseReferenceLine(line, m_dependencies);
			break;

		case S_DEPENDENTS:
			ParseReferenceLine(line, m_dependents);
			break;

		case S_CHANGES:{
			bool hasMarker = false;
			const QString item = RemoveListMarker(line, &hasMarker);
			const bool isIndented = rawLine.at(0).isSpace();

			if (isIndented && !hasMarker && canContinueChange && !m_changes.isEmpty()){
				m_changes.last() += QLatin1Char(' ') + item;
			}
			else if (!item.isEmpty()){
				m_changes << item;
			}

			canContinueChange = true;
			break;
		}

		case S_UNKNOWN:
			break;
		}
	}

	if (m_version.isEmpty()){
		m_warnings.prepend(QStringLiteral("The version (Version) is not given"));
	}
}


QString CVersionInfoFile::GetVersion() const
{
	return m_version;
}


QString CVersionInfoFile::GetReleaseDate() const
{
	return m_releaseDate;
}


QString CVersionInfoFile::GetDataCompatible() const
{
	return m_dataCompatible;
}


QString CVersionInfoFile::GetLastCompatibleVersion() const
{
	return m_lastCompatibleVersion;
}


QList<CVersionInfoFile::ServiceReference> CVersionInfoFile::GetDependencies() const
{
	return m_dependencies;
}


QList<CVersionInfoFile::ServiceReference> CVersionInfoFile::GetDependents() const
{
	return m_dependents;
}


QStringList CVersionInfoFile::GetChanges() const
{
	return m_changes;
}


QStringList CVersionInfoFile::GetWarnings() const
{
	return m_warnings;
}


// private methods

void CVersionInfoFile::ParseVersionLine(const QString& line, int lineNumber)
{
	QString key;
	QString value;
	if (!SplitKeyValue(line, key, value)){
		AddWarning(lineNumber, QStringLiteral("\"key = value\" expected: %1").arg(line));

		return;
	}

	const QString keyName = GetNormalizedName(key);

	if (keyName == QStringLiteral("version")){
		m_version = value;
	}
	else if (keyName == QStringLiteral("releasedate") || keyName == QStringLiteral("date")){
		QDate date = QDate::fromString(value, Qt::ISODate);
		if (!date.isValid()){
			date = QDate::fromString(value, QStringLiteral("dd.MM.yyyy"));
		}
		if (!date.isValid()){
			date = QDate::fromString(value, QStringLiteral("d.M.yyyy"));
		}

		if (date.isValid()){
			m_releaseDate = date.toString(Qt::ISODate);
		}
		else{
			m_releaseDate = value;

			AddWarning(lineNumber, QStringLiteral("the release date '%1' is not YYYY-MM-DD").arg(value));
		}
	}
	else if (keyName == QStringLiteral("datacompatible") || keyName == QStringLiteral("datacompatibility") || keyName == QStringLiteral("compatible")){
		const QString answer = value.toLower();

		static const QStringList yesValues = {
			QStringLiteral("yes"), QStringLiteral("y"), QStringLiteral("true"), QStringLiteral("1"),
			QString::fromUtf8("\xD0\xB4\xD0\xB0")	// "da"
		};
		static const QStringList noValues = {
			QStringLiteral("no"), QStringLiteral("n"), QStringLiteral("false"), QStringLiteral("0"),
			QString::fromUtf8("\xD0\xBD\xD0\xB5\xD1\x82")	// "net"
		};

		if (yesValues.contains(answer)){
			m_dataCompatible = QStringLiteral("yes");
		}
		else if (noValues.contains(answer)){
			m_dataCompatible = QStringLiteral("no");
		}
		else{
			AddWarning(lineNumber, QStringLiteral("DataCompatible must be yes or no, not '%1'").arg(value));
		}
	}
	else if (keyName == QStringLiteral("lastcompatibleversion")){
		m_lastCompatibleVersion = value;
	}
	else{
		AddWarning(lineNumber, QStringLiteral("unknown key %1").arg(key));
	}
}


void CVersionInfoFile::ParseReferenceLine(const QString& line, QList<ServiceReference>& references)
{
	const QString item = RemoveListMarker(line);

	ServiceReference reference;

	QString key;
	QString value;
	if (SplitKeyValue(item, key, value)){
		reference.service = key;
		reference.version = value;
	}
	else{
		reference.service = item;
	}

	// "Service = >= 1.2" is read as "Service = 1.2".
	while (reference.version.startsWith(QLatin1Char('>')) || reference.version.startsWith(QLatin1Char('='))){
		reference.version = reference.version.mid(1).trimmed();
	}

	if (!reference.service.isEmpty()){
		references << reference;
	}
}


void CVersionInfoFile::AddWarning(int lineNumber, const QString& text)
{
	m_warnings << QStringLiteral("Line %1: %2").arg(lineNumber).arg(text);
}


// private static methods

bool CVersionInfoFile::SplitKeyValue(const QString& line, QString& key, QString& value)
{
	const int equalIndex = int(line.indexOf(QLatin1Char('=')));
	const int colonIndex = int(line.indexOf(QLatin1Char(':')));

	int separatorIndex = equalIndex;
	if (separatorIndex < 0 || (colonIndex >= 0 && colonIndex < separatorIndex)){
		separatorIndex = colonIndex;
	}

	if (separatorIndex <= 0){
		return false;
	}

	key = line.left(separatorIndex).trimmed();
	value = line.mid(separatorIndex + 1).trimmed();

	return !key.isEmpty();
}


QString CVersionInfoFile::GetNormalizedName(const QString& name)
{
	QString retVal = name.toLower();
	retVal.remove(QLatin1Char(' '));
	retVal.remove(QLatin1Char('\t'));
	retVal.remove(QLatin1Char('-'));
	retVal.remove(QLatin1Char('_'));

	return retVal;
}


QString CVersionInfoFile::RemoveListMarker(const QString& line, bool* hadMarkerPtr)
{
	static const QString markers = QStringLiteral("-*") + QChar(0x2022);

	const bool hasMarker = !line.isEmpty() && markers.contains(line.at(0));
	if (hadMarkerPtr != nullptr){
		*hadMarkerPtr = hasMarker;
	}

	return hasMarker ? line.mid(1).trimmed() : line;
}


} // namespace agentinogql


