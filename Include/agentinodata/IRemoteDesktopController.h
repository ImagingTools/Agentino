// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// Qt includes
#include <QtCore/QByteArray>
#include <QtCore/QList>
#include <QtCore/QString>

// ACF includes
#include <istd/IChangeable.h>


namespace agentinodata
{


/**
	Interface to remote desktop sessions on the agent machine.

	A session runs AgentinoDesktopHost in the session of the logged-on user. Video and input
	go peer-to-peer over WebRTC; through the agent pass only the signaling messages (both
	directions) and the session state, both kept as an ordered event list per session.

	Implementations raise \ref CN_REMOTE_DESKTOP_EVENTS_CHANGED (change-info = sessionId as
	QByteArray) on every new event, so subscribers can push over GraphQL.

	\note Implementations must be callable from any thread: the agent serves GraphQL
	requests on worker threads.

	\ingroup RemoteDesktop
*/
class IRemoteDesktopController: virtual public istd::IChangeable
{
public:
	/**
		Raised when a session has a new event.
		Change-info value is the session id (QByteArray).
	*/
	static const QByteArray CN_REMOTE_DESKTOP_EVENTS_CHANGED;

	/**
		State of a session.
		\note The numeric values must stay in sync with the 'RemoteDesktopState' enum defined in RemoteDesktop.sdl.
	*/
	enum SessionState
	{
		SS_STARTING = 0,
		SS_WAITING_CONFIRMATION = 1,
		SS_ACCEPTED = 2,
		SS_CONNECTED = 3,
		SS_DISCONNECTED = 4,
		SS_REJECTED = 5,
		SS_CLOSED = 6
	};

	/**
		\note The numeric values must stay in sync with the 'RemoteDesktopEventKind' enum defined in RemoteDesktop.sdl.
	*/
	enum EventKind
	{
		EK_STATE = 0,
		EK_SIGNAL = 1
	};

	struct Event
	{
		qint64 sequence = 0;
		EventKind kind = EK_STATE;
		SessionState state = SS_STARTING;	///< EK_STATE only.
		QString reason;						///< EK_STATE only, may be empty.
		QString data;						///< EK_SIGNAL only: signaling message of the host as JSON text.
	};

	/**
		A STUN or TURN server of the peer connection. TURN servers come with short-lived
		credentials made by the server.
	*/
	struct IceServer
	{
		QString url;		///< stun:host[:port], turn:host[:port][?transport=udp|tcp] or turns:host[:port]
		QString username;
		QString credential;
	};

	struct OpenOptions
	{
		bool viewOnly = false;
		QString operatorName;
		/**
			Without the confirmation of the user. The server asks for it for an operator with the
			RemoteDesktopUnattended permission; the agent grants it only when the computer itself
			allows unattended access (a local setting the server cannot change).
		*/
		bool unattended = false;
		/// Servers of the peer connection; none: the computers reach each other in the local network only.
		QList<IceServer> iceServers;
	};

	/**
		Start a session: launches the helper in the console session. The helper asks the user for
		confirmation unless the session is unattended.
		\param unattended Filled with true when the session runs without confirmation.
		\return The new session identifier or an empty value on failure (\p errorMessage set).
	*/
	virtual QByteArray OpenSession(const OpenOptions& options, bool& unattended, QString& errorMessage) = 0;

	/**
		Pass a signaling message of the viewer (JSON object as text) to the helper.
	*/
	virtual bool SendSignal(const QByteArray& sessionId, const QString& data) = 0;

	/**
		End the session; the helper exits.
	*/
	virtual bool CloseSession(const QByteArray& sessionId) = 0;

	/**
		Events of the session from \p fromSequence on.
		\param nextSequence Filled with the sequence number to request next time.
		\param state Filled with the current state.
		\param active Filled with false once the session has ended, and for an unknown session.
	*/
	virtual QList<Event> GetEvents(
				const QByteArray& sessionId,
				qint64 fromSequence,
				qint64& nextSequence,
				SessionState& state,
				bool& active) const = 0;
};


} // namespace agentinodata
