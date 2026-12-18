// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// Qt includes
#include <QtCore/QMap>
#include <QtCore/QMutex>

// ACF includes
#include <imod/TSingleModelObserverBase.h>

// ImtCore includes
#include <imtservergql/CGqlPublisherCompBase.h>

// Agentino includes
#include <agentinodata/IRemoteDesktopController.h>


namespace agentgql
{


/**
	Publishes \c OnRemoteDesktopEventsChanged when a remote desktop session has new events
	(signaling of the helper, state changes).

	Same pattern as \ref CTerminalOutputPublisherComp: observes the session manager, filters
	the subscriptions by \c sessionId and pushes each subscriber only the events it has not
	received yet (per-subscription cursor). No push from RegisterSubscription itself: the
	client catches up with \c GetRemoteDesktopEvents.

	\ingroup RemoteDesktop
*/
class CRemoteDesktopEventsPublisherComp:
			public imtservergql::CGqlPublisherCompBase,
			public imod::TSingleModelObserverBase<istd::IChangeable>
{
public:
	typedef imtservergql::CGqlPublisherCompBase BaseClass;

	I_BEGIN_COMPONENT(CRemoteDesktopEventsPublisherComp);
		I_ASSIGN(
					m_sessionManagerCompPtr,
					"RemoteDesktopController",
					"Remote desktop session manager",
					true,
					"RemoteDesktopSessionManager");
		// The same component resolved as imod::IModel (see CTerminalOutputPublisherComp).
		I_ASSIGN(
					m_modelCompPtr,
					"Model",
					"Observed model (the remote desktop session manager) emitting CN_REMOTE_DESKTOP_EVENTS_CHANGED",
					true,
					"RemoteDesktopSessionManager");
	I_END_COMPONENT;

protected:
	// reimplemented (icomp::CComponentBase)
	virtual void OnComponentCreated() override;
	virtual void OnComponentDestroyed() override;

	// reimplemented (imtgql::IGqlSubscriberController)
	virtual bool RegisterSubscription(
				const QByteArray& subscriptionId,
				const imtgql::CGqlRequest& gqlRequest,
				const imtrest::IRequest& networkRequest,
				QString& errorMessage) override;
	virtual bool UnregisterSubscription(const QByteArray& connectionId, const QByteArray& subscriptionId) override;

	// reimplemented (imod::CSingleModelObserverBase)
	virtual void OnUpdate(const istd::IChangeable::ChangeSet& changeSet) override;

private:
	static QByteArray ExtractSessionId(const imtgql::CGqlRequest& gqlRequest);
	static qint64 ExtractFromSequence(const imtgql::CGqlRequest& gqlRequest);
	static QString StateToWire(agentinodata::IRemoteDesktopController::SessionState state);
	void PublishForSession(const QByteArray& sessionId);

private:
	I_REF(agentinodata::IRemoteDesktopController, m_sessionManagerCompPtr);
	I_REF(imod::IModel, m_modelCompPtr);

	typedef QPair<QByteArray, QByteArray> SubscriptionKey; // <connectionId, subscriptionId>
	mutable QMutex m_cursorMutex;
	QMap<SubscriptionKey, qint64> m_subscriptionCursors;
};


} // namespace agentgql
