// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// Qt includes
#include <QtCore/QByteArray>
#include <QtCore/QString>

// ImtCore includes
#include <imtcrypt/ISecretProtector.h>


namespace agentgql
{


/**
	Text that ties the id of an agent to the computer it was created on, stored next to the id in the settings.

	With a protector (Windows, DPAPI with the scope of the machine) the ids are encrypted with the key of the machine.
	Without one (Linux, macOS) a keyed hash of the machine id is stored with them; the machine id itself is not stored.

	This detects settings copied to another computer. It is no authentication: every process of the computer can create
	such a text.
*/
class CMachineBinding
{
public:
	enum class ReadResult
	{
		/// Created on this computer
		Own,
		/// Created on another computer, or damaged
		Foreign,
		/// The computer cannot check it now, e.g. the protection service does not work
		Unavailable
	};

	struct Identity
	{
		QString agentId;
		QString installationId;
	};

	/**
		\param protectorPtr	Protector with the scope of the machine, or \c nullptr to use \a machineId.
		\param machineId	Id of the machine given by the operating system, used without a protector only.
	*/
	CMachineBinding(const imtcrypt::ISecretProtector* protectorPtr, const QByteArray& machineId);

	/**
		\return Empty string if the ids cannot be bound to this computer.
	*/
	QString Create(const Identity& identity) const;
	ReadResult Read(const QString& binding, Identity& identity) const;

private:
	bool IsProtectorWorking() const;
	bool UnprotectIdentity(const QByteArray& protectedData, Identity& identity) const;
	QString GetMachineHash() const;

private:
	const imtcrypt::ISecretProtector* m_protectorPtr;
	QByteArray m_machineId;
};


} // namespace agentgql
