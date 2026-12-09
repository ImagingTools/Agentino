// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#include <agentinogql/CSynchronizedServerConnectionComp.h>


// ACF includes
#include <istd/CChangeNotifier.h>
#include <iser/IArchive.h>


namespace agentinogql
{


// public methods

// reimplemented (imtcom::IServerConnectionInterface)

int CSynchronizedServerConnectionComp::GetConnectionFlags() const
{
	QMutexLocker locker(&m_connectionMutex);

	return m_connection.GetConnectionFlags();
}


void CSynchronizedServerConnectionComp::SetConnectionFlags(int /*connectionFlags*/)
{
}


QString CSynchronizedServerConnectionComp::GetHost() const
{
	QMutexLocker locker(&m_connectionMutex);

	return m_connection.GetHost();
}


void CSynchronizedServerConnectionComp::SetHost(const QString& /*host*/)
{
}


int CSynchronizedServerConnectionComp::GetPort(ProtocolType protocol) const
{
	QMutexLocker locker(&m_connectionMutex);

	return m_connection.GetPort(protocol);
}


void CSynchronizedServerConnectionComp::SetPort(ProtocolType /*protocol*/, int /*port*/)
{
}


imtcom::IServerConnectionInterface::ProtocolTypes CSynchronizedServerConnectionComp::GetSupportedProtocols() const
{
	QMutexLocker locker(&m_connectionMutex);

	return m_connection.GetSupportedProtocols();
}


bool CSynchronizedServerConnectionComp::GetUrl(ProtocolType protocol, QUrl& url) const
{
	QMutexLocker locker(&m_connectionMutex);

	return m_connection.GetUrl(protocol, url);
}


QString CSynchronizedServerConnectionComp::GetPath(ProtocolType protocol) const
{
	QMutexLocker locker(&m_connectionMutex);

	return m_connection.GetPath(protocol);
}


void CSynchronizedServerConnectionComp::SetPath(ProtocolType /*protocol*/, const QString& /*path*/)
{
}


// reimplemented (iser::ISerializable)

bool CSynchronizedServerConnectionComp::Serialize(iser::IArchive& archive)
{
	if (!archive.IsStoring()){
		return false;
	}

	QMutexLocker locker(&m_connectionMutex);

	return m_connection.Serialize(archive);
}


// protected methods

// reimplemented (imod::CMultiModelDispatcherBase)

void CSynchronizedServerConnectionComp::OnModelChanged(int /*modelId*/, const istd::IChangeable::ChangeSet& /*changeSet*/)
{
	ReadSource();
}


// reimplemented (icomp::CComponentBase)

void CSynchronizedServerConnectionComp::OnComponentCreated()
{
	BaseClass::OnComponentCreated();

	ReadSource();

	if (m_sourceModelCompPtr.IsValid()){
		BaseClass2::RegisterModel(m_sourceModelCompPtr.GetPtr());
	}
}


void CSynchronizedServerConnectionComp::OnComponentDestroyed()
{
	BaseClass2::UnregisterAllModels();

	BaseClass::OnComponentDestroyed();
}


// private methods

void CSynchronizedServerConnectionComp::ReadSource()
{
	if (!m_sourceCompPtr.IsValid()){
		return;
	}

	// The source is read in the thread of its change; the lock guards the copy against its readers
	imtcom::CServerConnectionInterfaceParam connection;
	connection.SetConnectionFlags(m_sourceCompPtr->GetConnectionFlags());
	connection.SetHost(m_sourceCompPtr->GetHost());

	const ProtocolTypes protocols = m_sourceCompPtr->GetSupportedProtocols();
	for (const ProtocolType protocol: protocols){
		connection.RegisterProtocol(protocol);
		connection.SetPort(protocol, m_sourceCompPtr->GetPort(protocol));
		connection.SetPath(protocol, m_sourceCompPtr->GetPath(protocol));
	}

	{
		QMutexLocker locker(&m_connectionMutex);

		if (m_connection.IsEqual(connection)){
			return;
		}
	}

	// The observers (e.g. a WebSocket client) are told about a real change only. The notifier is declared before
	// the locker: the lock is released before the observers are notified.
	istd::CChangeNotifier changeNotifier(this);
	QMutexLocker locker(&m_connectionMutex);

	m_connection.CopyFrom(connection);
}


} // namespace agentinogql


