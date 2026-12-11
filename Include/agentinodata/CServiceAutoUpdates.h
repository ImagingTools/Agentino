// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// Qt includes
#include <QtCore/QMap>
#include <QtCore/QMutex>
#include <QtCore/QPair>

// ACF includes
#include <iser/ISerializable.h>

// Agentino includes
#include <agentinodata/IServiceAutoUpdates.h>


namespace agentinodata
{


class CServiceAutoUpdates:
			virtual public IServiceAutoUpdates,
			virtual public iser::ISerializable
{
public:
	/**
		Get the first time of day timeMinutes (minutes after midnight, local time) later than afterTime.
	*/
	static QDateTime GetNextTimeOfDay(int timeMinutes, const QDateTime& afterTime);

	/**
		Get the time of the update after the update at runTime: periodDays days later, at the time of day timeMinutes.
		The days are counted from the date of runTime (a change of the daylight saving time does not shift the time of day).
	*/
	static QDateTime GetNextPeriodTime(int timeMinutes, int periodDays, const QDateTime& runTime);

	/**
		The time of day in the allowed range: 0 - 23:59.
	*/
	static int GetValidTimeMinutes(int timeMinutes);

	/**
		The period in the allowed range: 1 - 365 days.
	*/
	static int GetValidPeriodDays(int periodDays);

	// reimplemented (agentinodata::IServiceAutoUpdates)
	virtual QList<AutoUpdate> GetAutoUpdates() const override;
	virtual bool GetAutoUpdate(const QByteArray& serviceTypeId, const QString& operatingSystem, AutoUpdate& autoUpdate) const override;
	virtual void SetAutoUpdate(const AutoUpdate& autoUpdate) override;
	virtual void SetNextRunTimes(
				const QByteArray& serviceTypeId,
				const QString& operatingSystem,
				const QMap<QByteArray, QDateTime>& nextRunTimes) override;

	// reimplemented (iser::ISerializable)
	virtual bool Serialize(iser::IArchive& archive) override;

	// reimplemented (istd::IChangeable)
	virtual int GetSupportedOperations() const override;
	virtual bool CopyFrom(const IChangeable& object, CompatibilityMode mode = CM_WITHOUT_REFS) override;
	virtual bool IsEqual(const istd::IChangeable& object) const override;
	virtual istd::IChangeableUniquePtr CloneMe(CompatibilityMode mode = CM_WITHOUT_REFS) const override;
	virtual bool ResetData(CompatibilityMode mode = CM_WITHOUT_REFS) override;

protected:
	// Key: the service type ID and the operating system family.
	typedef QPair<QByteArray, QString> AutoUpdateKey;
	typedef QMap<AutoUpdateKey, AutoUpdate> AutoUpdates;

	/**
		Get a copy of the automatic updates (the mutex is locked for the copy).
	*/
	AutoUpdates GetAutoUpdateMap() const;

	/**
		Whether the automatic updates are the same.
	*/
	static bool IsSameAutoUpdate(const AutoUpdate& autoUpdate1, const AutoUpdate& autoUpdate2);

	/**
		Get the local time of the date and the time of day; a time of day skipped by the change to the daylight saving
		time is moved an hour later.
	*/
	static QDateTime GetLocalTime(const QDate& date, const QTime& time);

	/**
		Serialize the automatic update of an agent.
	*/
	static bool SerializeAgent(iser::IArchive& archive, AgentAutoUpdate& agent);

	AutoUpdates m_autoUpdates;

	// The automatic updates are read and changed by the request handlers of all the worker threads of the server and by
	// the scheduler. It is never held while the observers are notified (they store the automatic updates - Serialize).
	mutable QMutex m_mutex;
};


} // namespace agentinodata


