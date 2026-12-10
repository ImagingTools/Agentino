// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// Qt includes
#include <QtCore/QList>
#include <QtCore/QString>
#include <QtCore/QStringList>

// Agentino includes
#include <agentinodata/IProcessHost.h>
#include <agentinodata/IServiceStatusProvider.h>


#undef StartService

namespace agentinodata
{


/**
	Interface for controller an service.
	\ingroup Service
*/
class IServiceController: virtual public IServiceStatusProvider
{
public:
	virtual bool StartService(const QByteArray& serviceId) = 0;
	virtual bool StopService(const QByteArray& serviceId) = 0;

	/**
		Take over a process of the service started outside the agent: a running process of the executable of the
		service (IServiceInfo::GetServicePath) the agent does not supervise. The service is running then and
		StopService stops it. A service whose process the agent supervises is left as it is.
		The update of a service uses it: the files of a running process must not be replaced.
		\param isAdopted	Set to \c true if a process was taken over.
		\return	\c false if a process was found but cannot be taken over (\c errorMessage tells why).
	*/
	virtual bool AdoptExternalProcess(const QByteArray& serviceId, bool& isAdopted, QString& errorMessage) = 0;

	/**
		Stop the processes using the files (they have opened, loaded or run them), except the agent itself: the
		process of a service of the agent is stopped as the service, another process is ended. The update of a
		service uses it before the files of the service are replaced; it is called again until no process is left.
		Walks the process table.
		\param force				End the processes by force (SIGKILL; on Windows they are terminated anyway).
		\param stoppedServiceIds	Set to the services of the agent this call has stopped (they were running).
		\param agentFilePaths		Set to the files the agent itself uses (e.g. the plugins of a service it has loaded).
		\param remainingProcesses	Set to the processes still using the files (being stopped or not stoppable), as
									"<executable> (PID <pid>)".
		\param endedExecutables		Set to the other processes this call ends whose executable is one of the files
									(they run the executable, not only use it): their commands, read before they are
									ended, to start them again after the update (StartProcess). A process whose command
									is not known or that runs as another user has the reason in its errorMessage. A
									process being ended (not on Windows) is given by every call until it has ended.
		\return	\c false if the users of the files cannot be looked for (\c errorMessage tells why).
	*/
	virtual bool StopFileUsers(
				const QStringList& filePaths,
				bool force,
				QList<QByteArray>& stoppedServiceIds,
				QStringList& agentFilePaths,
				QStringList& remainingProcesses,
				QList<IProcessHost::ProcessCommand>& endedExecutables,
				QString& errorMessage) = 0;

	/**
		Start a process ended by StopFileUsers again with its command (IProcessHost::StartProcess): detached from
		the agent, not as a service.
	*/
	virtual bool StartProcess(const IProcessHost::ProcessCommand& command, qint64& pid, QString& errorMessage) = 0;
};


} // namespace agentinodata


