// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#include <agentgql/CRemoteDesktopEventsPublisherComp.h>


// Qt includes
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QMutexLocker>


namespace agentgql
{


// protected methods

// reimplemented (icomp::CComponentBase)

void CRemoteDesktopEventsPublisherComp::OnComponentCreated()
{
	BaseClass::OnComponentCreated();

	if (m_modelCompPtr.IsValid()){
		m_modelCompPtr->AttachObserver(this);
	}
	else{
		SendErrorMessage(
					0,
					"Attribute 'Model' is not set: remote desktop events are not published",
					"CRemoteDesktopEventsPublisherComp");
	}
}


void CRemoteDesktopEventsPublisherComp::OnComponentDestroyed()
{
	if (m_modelCompPtr.IsValid()){
		m_modelCompPtr->DetachObserver(this);
	}

	BaseClass::OnComponentDestroyed();
}


// reimplemented (imtgql::IGqlSubscriberController)

bool CRemoteDesktopEventsPublisherComp::RegisterSubscription(
			const QByteArray& subscriptionId,
			const imtgql::CGqlRequest& gqlRequest,
			const imtrest::IRequest& networkRequest,
			QString& errorMessage)
{
	if (!BaseClass::RegisterSubscription(subscriptionId, gqlRequest, networkRequest, errorMessage)){
		return false;
	}

	const qint64 cursor = ExtractFromSequence(gqlRequest);

	QMutexLocker locker(&m_cursorMutex);
	m_subscriptionCursors.insert(qMakePair(GetConnectionId(networkRequest), subscriptionId), cursor);

	return true;
}


bool CRemoteDesktopEventsPublisherComp::UnregisterSubscription(const QByteArray& connectionId, const QByteArray& subscriptionId)
{
	{
		QMutexLocker locker(&m_cursorMutex);
		m_subscriptionCursors.remove(qMakePair(connectionId, subscriptionId));
	}

	return BaseClass::UnregisterSubscription(connectionId, subscriptionId);
}


// reimplemented (imod::CSingleModelObserverBase)

void CRemoteDesktopEventsPublisherComp::OnUpdate(const istd::IChangeable::ChangeSet& changeSet)
{
	const QVariant info = changeSet.GetChangeInfo(agentinodata::IRemoteDesktopController::CN_REMOTE_DESKTOP_EVENTS_CHANGED);
	if (!info.isValid()){
		return;
	}

	const QByteArray sessionId = info.toByteArray();
	if (!sessionId.isEmpty()){
		PublishForSession(sessionId);
	}
}


// private methods

QByteArray CRemoteDesktopEventsPublisherComp::ExtractSessionId(const imtgql::CGqlRequest& gqlRequest)
{
	const imtgql::CGqlParamObject* inputPtr = gqlRequest.GetParamObject("input");
	if (inputPtr == nullptr){
		return QByteArray();
	}

	return inputPtr->GetParamArgumentValue("sessionId").toByteArray();
}


qint64 CRemoteDesktopEventsPublisherComp::ExtractFromSequence(const imtgql::CGqlRequest& gqlRequest)
{
	const imtgql::CGqlParamObject* inputPtr = gqlRequest.GetParamObject("input");
	if (inputPtr == nullptr){
		return 0;
	}

	const QVariant value = inputPtr->GetParamArgumentValue("fromSequence");
	if (!value.isValid() || value.isNull()){
		return 0;
	}

	bool ok = false;
	const qint64 fromSequence = value.toLongLong(&ok);

	return (ok && fromSequence > 0) ? fromSequence : 0;
}


QString CRemoteDesktopEventsPublisherComp::StateToWire(agentinodata::IRemoteDesktopController::SessionState state)
{
	switch (state){
	case agentinodata::IRemoteDesktopController::SS_WAITING_CONFIRMATION:
		return QStringLiteral("WAITING_CONFIRMATION");
	case agentinodata::IRemoteDesktopController::SS_ACCEPTED:
		return QStringLiteral("ACCEPTED");
	case agentinodata::IRemoteDesktopController::SS_CONNECTED:
		return QStringLiteral("CONNECTED");
	case agentinodata::IRemoteDesktopController::SS_DISCONNECTED:
		return QStringLiteral("DISCONNECTED");
	case agentinodata::IRemoteDesktopController::SS_REJECTED:
		return QStringLiteral("REJECTED");
	case agentinodata::IRemoteDesktopController::SS_CLOSED:
		return QStringLiteral("CLOSED");
	case agentinodata::IRemoteDesktopController::SS_STARTING:
	default:
		return QStringLiteral("STARTING");
	}
}


void CRemoteDesktopEventsPublisherComp::PublishForSession(const QByteArray& sessionId)
{
	if (!m_sessionManagerCompPtr.IsValid()){
		return;
	}

	static const QByteArray s_commandId = QByteArrayLiteral("OnRemoteDesktopEventsChanged");

	// Hold the publisher mutex for the whole push (see CGqlPublisherCompBase::PublishDataFiltered).
	QMutexLocker locker(&m_mutex);

	for (const RequestNetworks& entry : m_registeredSubscribers){
		if (entry.gqlRequest.GetCommandId() != s_commandId || ExtractSessionId(entry.gqlRequest) != sessionId){
			continue;
		}

		for (auto it = entry.networkRequests.constBegin(); it != entry.networkRequests.constEnd(); ++it){
			const QByteArray& subscriptionId = it.key();
			for (const imtrest::IRequest* networkRequestPtr : it.value()){
				if (networkRequestPtr == nullptr){
					continue;
				}

				const SubscriptionKey cursorKey = qMakePair(GetConnectionId(*networkRequestPtr), subscriptionId);

				qint64 fromSequence = 0;
				{
					QMutexLocker cursorLocker(&m_cursorMutex);
					fromSequence = m_subscriptionCursors.value(cursorKey, 0);
				}

				qint64 nextSequence = fromSequence;
				agentinodata::IRemoteDesktopController::SessionState state = agentinodata::IRemoteDesktopController::SS_CLOSED;
				bool active = false;
				const QList<agentinodata::IRemoteDesktopController::Event> events =
							m_sessionManagerCompPtr->GetEvents(sessionId, fromSequence, nextSequence, state, active);
				if (events.isEmpty() && active){
					continue;
				}

				QJsonArray eventsArray;
				for (const agentinodata::IRemoteDesktopController::Event& event : events){
					QJsonObject eventObject;
					eventObject.insert(QStringLiteral("sequence"), static_cast<qint64>(event.sequence));
					if (event.kind == agentinodata::IRemoteDesktopController::EK_SIGNAL){
						eventObject.insert(QStringLiteral("kind"), QStringLiteral("SIGNAL"));
						eventObject.insert(QStringLiteral("data"), event.data);
					}
					else{
						eventObject.insert(QStringLiteral("kind"), QStringLiteral("STATE"));
						eventObject.insert(QStringLiteral("state"), StateToWire(event.state));
						eventObject.insert(QStringLiteral("reason"), event.reason);
					}
					eventsArray.append(eventObject);
				}

				QJsonObject payload;
				payload.insert(QStringLiteral("sessionId"), QString::fromUtf8(sessionId));
				payload.insert(QStringLiteral("events"), eventsArray);
				payload.insert(QStringLiteral("nextSequence"), static_cast<qint64>(nextSequence));
				payload.insert(QStringLiteral("state"), StateToWire(state));
				payload.insert(QStringLiteral("active"), active);

				const QByteArray body = QJsonDocument(payload).toJson(QJsonDocument::Compact);
				if (!PushDataToSubscriber(subscriptionId, s_commandId, body, *networkRequestPtr)){
					SendErrorMessage(
								0,
								QString("Unable to push remote desktop events for session '%1' (subscription '%2')")
											.arg(QString::fromUtf8(sessionId), QString::fromUtf8(subscriptionId)),
								"CRemoteDesktopEventsPublisherComp");
					continue;
				}

				QMutexLocker cursorLocker(&m_cursorMutex);
				m_subscriptionCursors.insert(cursorKey, nextSequence);
			}
		}
	}
}


} // namespace agentgql
