// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#include <agentinogql/CRemoteDesktopIceServersComp.h>


// Qt includes
#include <QtCore/QCryptographicHash>
#include <QtCore/QDateTime>
#include <QtCore/QMessageAuthenticationCode>
#include <QtCore/QRegularExpression>
#include <QtCore/QUrl>


namespace agentinogql
{


namespace
{


/**
	\p entry for a message: fixed credentials replaced, they are not for logs.
*/
QString WithoutCredentials(const QString& entry)
{
	const qsizetype query = entry.indexOf(QLatin1Char('?'));
	const qsizetype at = entry.lastIndexOf(QLatin1Char('@'), query < 0 ? -1 : query - 1);
	if (at < 0){
		return entry;
	}
	const qsizetype colon = entry.indexOf(QLatin1Char(':'));

	return entry.left(colon + 1) + QStringLiteral("***") + entry.mid(at);
}


} // namespace


// reimplemented (agentinodata::IRemoteDesktopIceServerProvider)

QList<CRemoteDesktopIceServersComp::IceServer> CRemoteDesktopIceServersComp::GetIceServers(const QByteArray& userId) const
{
	if (!m_serversCompPtr.IsValid()){
		return QList<IceServer>();
	}

	const QString text = m_serversCompPtr->GetText();
	if (text.trimmed().isEmpty()){
		return QList<IceServer>();
	}

	const QByteArray secret = m_turnSecretCompPtr.IsValid() ? m_turnSecretCompPtr->GetText().toUtf8() : QByteArray();
	const int lifetime = m_credentialLifetimeAttrPtr.IsValid() ? *m_credentialLifetimeAttrPtr : 86400;
	const qint64 expiry = QDateTime::currentSecsSinceEpoch() + qMax(60, lifetime);

	QStringList problems;
	const QList<IceServer> retVal = ParseServers(text, secret, userId, expiry, problems);
	for (const QString& problem: std::as_const(problems)){
		SendWarningMessage(0, QStringLiteral("Remote desktop: a server of the connection left out: %1").arg(problem), "CRemoteDesktopIceServersComp");
	}

	return retVal;
}


// public static methods

QList<CRemoteDesktopIceServersComp::IceServer> CRemoteDesktopIceServersComp::ParseServers(
			const QString& text,
			const QByteArray& secret,
			const QByteArray& userId,
			qint64 expiry,
			QStringList& problems)
{
	QList<IceServer> retVal;

	static const QRegularExpression separators(QStringLiteral("[\\s,;]+"));
	const QStringList entries = text.split(separators, Qt::SkipEmptyParts);
	for (const QString& entry: entries){
		const qsizetype colon = entry.indexOf(QLatin1Char(':'));
		const QString scheme = colon > 0 ? entry.left(colon).toLower() : QString();
		const bool isTurn = scheme == QStringLiteral("turn") || scheme == QStringLiteral("turns");
		if (!isTurn && scheme != QStringLiteral("stun")){
			problems << QStringLiteral("'%1': not a STUN or TURN server (stun:, turn:, turns:)").arg(WithoutCredentials(entry));

			continue;
		}

		IceServer server;
		QString rest = entry.mid(colon + 1);
		const qsizetype query = rest.indexOf(QLatin1Char('?'));
		const qsizetype at = rest.lastIndexOf(QLatin1Char('@'), query < 0 ? -1 : query - 1);
		if (at >= 0){
			// Fixed credentials: turn:user:password@host
			const QString userInfo = rest.left(at);
			rest = rest.mid(at + 1);
			if (isTurn){
				const qsizetype separator = userInfo.indexOf(QLatin1Char(':'));
				server.username = QUrl::fromPercentEncoding(userInfo.left(separator).toUtf8());
				server.credential = separator >= 0 ? QUrl::fromPercentEncoding(userInfo.mid(separator + 1).toUtf8()) : QString();
			}
		}

		if (rest.isEmpty() || rest.startsWith(QLatin1Char('?')) || rest.startsWith(QLatin1Char(':'))){
			problems << QStringLiteral("'%1': no host").arg(WithoutCredentials(entry));

			continue;
		}
		server.url = scheme + QLatin1Char(':') + rest;

		if (isTurn){
			if (server.username.isEmpty()){
				if (secret.isEmpty()){
					problems << QStringLiteral("'%1': a TURN server needs the shared secret or credentials in its URL").arg(server.url);

					continue;
				}
				MakeTurnCredentials(secret, userId, expiry, server.username, server.credential);
			}
			else if (server.credential.isEmpty()){
				problems << QStringLiteral("'%1': the credentials in the URL have no password").arg(server.url);

				continue;
			}
		}

		retVal.append(server);
	}

	return retVal;
}


void CRemoteDesktopIceServersComp::MakeTurnCredentials(
			const QByteArray& secret,
			const QByteArray& userId,
			qint64 expiry,
			QString& username,
			QString& credential)
{
	username = QString::number(expiry) + QLatin1Char(':') + QString::fromUtf8(userId.isEmpty() ? QByteArrayLiteral("agentino") : userId);
	const QByteArray hash = QMessageAuthenticationCode::hash(username.toUtf8(), secret, QCryptographicHash::Sha1);
	credential = QString::fromLatin1(hash.toBase64());
}


} // namespace agentinogql


