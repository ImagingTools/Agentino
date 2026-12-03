// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#include <agentinogql/CServiceVersionPaths.h>


// Qt includes
#include <QtCore/QDir>


namespace agentinogql
{


// public static methods

QString CServiceVersionPaths::GetDisplayPath(const QString& path)
{
	const bool hasDriveLetter = (path.size() >= 2) && path.at(0).isLetter() && (path.at(1) == QLatin1Char(':'));
	const bool isUncPath = path.startsWith(QStringLiteral("//")) || path.startsWith(QStringLiteral("\\\\"));

	return (hasDriveLetter || isUncPath) ? QDir::toNativeSeparators(path) : path;
}


bool CServiceVersionPaths::IsPathInsideFolder(const QString& path, const QString& folder)
{
	const QString cleanFolder = QDir::cleanPath(QDir::fromNativeSeparators(folder));
	const QString cleanPath = QDir::cleanPath(QDir::fromNativeSeparators(path));
	if (cleanFolder.isEmpty() || cleanPath == cleanFolder){
		return false;
	}

	// A root ("C:/", "/") already ends with the separator
	const QString prefix = cleanFolder.endsWith(QLatin1Char('/')) ? cleanFolder : cleanFolder + QLatin1Char('/');

	return cleanPath.startsWith(prefix);
}


QString CServiceVersionPaths::GetParentPath(const QString& path)
{
	QString cleanPath = path;
	while (cleanPath.size() > 1 && cleanPath.endsWith(QLatin1Char('/'))){
		cleanPath.chop(1);
	}

	const qsizetype separatorIndex = cleanPath.lastIndexOf(QLatin1Char('/'));
	if (separatorIndex < 0 || cleanPath == QStringLiteral("/")){
		return QString();
	}

	return (separatorIndex == 0) ? QStringLiteral("/") : cleanPath.left(separatorIndex);
}


} // namespace agentinogql


