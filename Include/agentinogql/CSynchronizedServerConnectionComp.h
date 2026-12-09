// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// Qt includes
#include <QtCore/QMutex>

// ACF includes
#include <icomp/CComponentBase.h>
#include <imod/CMultiModelDispatcherBase.h>
#include <imod/IModel.h>

// ImtCore includes
#include <imtcom/CServerConnectionInterfaceParam.h>


namespace agentinogql
{


/**
	Copy of the server connection of the settings for the readers in the worker threads of the server, as
	CSynchronizedTextParamComp is for a text: the flags, the host, the ports and the paths of 'Source' are copied when the
	source changes, in the thread of the change, and given out under a lock of the copy. It is read-only: its setters do
	nothing, the settings are changed in the source.
	It is a model (icomp::TModelCompWrap in the package): a change of the copy is told to its observers in the thread
	of the change, e.g. to a WebSocket client that connects to the new server.
*/
class CSynchronizedServerConnectionComp:
			public icomp::CComponentBase,
			private imod::CMultiModelDispatcherBase,
			virtual public imtcom::IServerConnectionInterface
{
public:
	typedef icomp::CComponentBase BaseClass;
	typedef imod::CMultiModelDispatcherBase BaseClass2;

	I_BEGIN_COMPONENT(CSynchronizedServerConnectionComp);
		I_REGISTER_INTERFACE(imtcom::IServerConnectionInterface);
		I_REGISTER_INTERFACE(iser::ISerializable);
		I_ASSIGN(m_sourceCompPtr, "Source", "Server connection of the settings the copy is taken from", true, "Source");
		I_ASSIGN_TO(m_sourceModelCompPtr, m_sourceCompPtr, true);
	I_END_COMPONENT;

	// reimplemented (imtcom::IServerConnectionInterface)
	virtual int GetConnectionFlags() const override;
	virtual void SetConnectionFlags(int connectionFlags) override;
	virtual QString GetHost() const override;
	virtual void SetHost(const QString& host) override;
	virtual int GetPort(ProtocolType protocol) const override;
	virtual void SetPort(ProtocolType protocol, int port) override;
	virtual ProtocolTypes GetSupportedProtocols() const override;
	virtual bool GetUrl(ProtocolType protocol, QUrl& url) const override;
	virtual QString GetPath(ProtocolType protocol) const override;
	virtual void SetPath(ProtocolType protocol, const QString& path) override;

	// reimplemented (iser::ISerializable)
	/**
		Stores the connection; a read-only copy is not loaded.
	*/
	virtual bool Serialize(iser::IArchive& archive) override;

protected:
	// reimplemented (imod::CMultiModelDispatcherBase)
	virtual void OnModelChanged(int modelId, const istd::IChangeable::ChangeSet& changeSet) override;

	// reimplemented (icomp::CComponentBase)
	virtual void OnComponentCreated() override;
	virtual void OnComponentDestroyed() override;

private:
	void ReadSource();

private:
	I_REF(imtcom::IServerConnectionInterface, m_sourceCompPtr);
	I_REF(imod::IModel, m_sourceModelCompPtr);

	mutable QMutex m_connectionMutex;
	imtcom::CServerConnectionInterfaceParam m_connection;
};


} // namespace agentinogql
