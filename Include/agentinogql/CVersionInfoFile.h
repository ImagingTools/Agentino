// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// Qt includes
#include <QtCore/QByteArray>
#include <QtCore/QList>
#include <QtCore/QString>
#include <QtCore/QStringList>


namespace agentinogql
{


/**
	Information of a version of a service: the file "version.info" of the archive of the version
	(see Docs/ServiceUpdateScripts/version.info).

	The format is made to be written by hand - sections, "key = value" lines and comments:

		# comment (also "; comment")
		[Version]
		Version = 1.2.0.513
		ReleaseDate = 2026-11-30            (YYYY-MM-DD or DD.MM.YYYY)
		DataCompatible = yes                (yes / no: the version works with the data of the former versions)
		LastCompatibleVersion = 1.1.0.400   (the oldest version whose data the version works with)

		[Dependencies]                      (the services this service depends on)
		AuthService = 2.0.0                 (<service> = <minimal compatible version>, the version may be omitted)

		[Dependents]                        (the services depending on this service)
		ReportService = 3.1.0

		[Changes]                           (one item per line, "-" or "*" in front is optional;
		- Added the export of the reports    an indented line without a marker continues the item)

	The text is UTF-8 (a BOM is skipped); the names of the sections and the keys ignore the case, spaces,
	"-" and "_"; ":" may be used instead of "=". Keys before the first section belong to [Version].
	An unknown section or key and a wrong value are not errors: they are reported in GetWarnings().
*/
class CVersionInfoFile
{
public:
	/**
		A service and its version in the dependencies of a version.
	*/
	struct ServiceReference
	{
		QString service;
		// Empty if not given
		QString version;
	};

	/**
		Result of the reading of the file from an archive.
	*/
	enum ReadResult
	{
		RR_FOUND,
		RR_NOT_FOUND,
		RR_ERROR
	};

	/**
		Name of the file in the archive.
	*/
	static QString GetFileName();

	/**
		Read the file from the archive (zip) without unpacking the archive: only the entry of the file is
		decompressed. The file is the "version.info" (the case is ignored) nearest to the root of the archive.
		\param entryName	path of the file inside the archive.
		\return RR_NOT_FOUND if the archive has no such file, RR_ERROR (with \a errorMessage) if the archive
				cannot be read.
	*/
	static ReadResult ReadFromArchive(const QString& archivePath, QByteArray& data, QString& entryName, QString& errorMessage);

	/**
		Parse the text of the file. The former content is cleared.
	*/
	void Parse(const QByteArray& data);

	QString GetVersion() const;
	/**
		Release date: "YYYY-MM-DD" if the date was recognized, otherwise as written in the file.
	*/
	QString GetReleaseDate() const;
	/**
		Compatibility with the data of the former versions: "yes", "no" or empty (not given).
	*/
	QString GetDataCompatible() const;
	QString GetLastCompatibleVersion() const;
	QList<ServiceReference> GetDependencies() const;
	QList<ServiceReference> GetDependents() const;
	QStringList GetChanges() const;
	/**
		Problems of the file: unknown sections or keys, wrong values ("Line <n>: ...").
	*/
	QStringList GetWarnings() const;

private:
	enum Section
	{
		S_VERSION,
		S_DEPENDENCIES,
		S_DEPENDENTS,
		S_CHANGES,
		S_UNKNOWN
	};

	void ParseVersionLine(const QString& line, int lineNumber);
	void ParseReferenceLine(const QString& line, QList<ServiceReference>& references);
	void AddWarning(int lineNumber, const QString& text);

	/**
		Split "key = value" (or "key: value") at the first separator. False if there is none.
	*/
	static bool SplitKeyValue(const QString& line, QString& key, QString& value);

	/**
		Name of a section or a key compared: lower case, without spaces, "-" and "_".
	*/
	static QString GetNormalizedName(const QString& name);

	/**
		Remove the list marker ("-", "*", "•") at the beginning of the line.
	*/
	static QString RemoveListMarker(const QString& line, bool* hadMarkerPtr = nullptr);

private:
	QString m_version;
	QString m_releaseDate;
	QString m_dataCompatible;
	QString m_lastCompatibleVersion;
	QList<ServiceReference> m_dependencies;
	QList<ServiceReference> m_dependents;
	QStringList m_changes;
	QStringList m_warnings;
};


} // namespace agentinogql


