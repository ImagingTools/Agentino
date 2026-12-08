// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// Qt includes
#include <QtCore/QAtomicInt>
#include <QtCore/QMap>
#include <QtCore/QMutex>
#include <QtCore/QObject>
#include <QtCore/QPair>
#include <QtCore/QStringList>
#include <QtCore/QThreadPool>

// ACF includes
#include <ilog/TLoggerCompWrap.h>
#include <imod/IModel.h>
#include <imod/CSingleModelObserverBase.h>
#include <iser/ISerializable.h>
#include <iser/CArchiveTag.h>

// ImtCore includes
#include <imtfile/IFileSystemStructureProvider.h>

// Agentino includes
#include <agentinodata/IServiceVersionFolders.h>
#include <agentinodata/IServiceVersionUpdates.h>


class QTimer;


namespace agentinodata
{


/**
	New versions of the services (see IServiceVersionUpdates): the folders of the versions
	(ServiceVersionFolders) are looked into every CheckInterval seconds and once a folder of the versions
	is changed. The folders of the versions known at the last look, and the new versions not seen yet,
	are serializable: a FileAutoPersistence keeps them between the starts of the server, so the versions
	added while the server was stopped are new as well.

	A folder of the versions on the disk of this server is read from the disk, another one (a folder of the version
	repository) by ServiceVersionFileSystem.
	One instance is shared by the request handlers of all the worker threads: the folders are looked into on a thread
	of the component, one look at a time (reading a folder of the repository waits for its server, which must not
	block the main thread); the requests read and change the state under a mutex.
*/
class CServiceVersionUpdatesComp:
			public QObject,
			public ilog::CLoggerComponentBase,
			public imod::CSingleModelObserverBase,
			virtual public IServiceVersionUpdates,
			virtual public iser::ISerializable
{
	Q_OBJECT
public:
	typedef ilog::CLoggerComponentBase BaseClass;

	I_BEGIN_COMPONENT(CServiceVersionUpdatesComp);
		I_REGISTER_INTERFACE(IServiceVersionUpdates);
		I_REGISTER_INTERFACE(iser::ISerializable);
		I_REGISTER_INTERFACE(istd::IChangeable);
		I_ASSIGN(m_serviceVersionFoldersCompPtr, "ServiceVersionFolders", "Folders of the versions of the services looked into for new versions", true, "ServiceVersionFolders");
		I_ASSIGN_TO(m_serviceVersionFoldersModelCompPtr, m_serviceVersionFoldersCompPtr, false);
		I_ASSIGN(m_serviceVersionFileSystemCompPtr, "ServiceVersionFileSystem", "File system the folders of the versions not on the disk of this server are read in (the version repository)", false, "ServiceVersionFileSystem");
		I_ASSIGN(m_checkIntervalAttrPtr, "CheckInterval", "Time in seconds between two looks into the folders of the versions for new versions", false, 300);
	I_END_COMPONENT;

	CServiceVersionUpdatesComp();

	// reimplemented (agentinodata::IServiceVersionUpdates)
	virtual QList<ServiceUpdate> GetServiceUpdates() const override;
	virtual void SetUpdatesViewed(const QByteArray& serviceTypeId, const QString& operatingSystem) override;
	virtual void CheckUpdates() override;

	// reimplemented (iser::ISerializable)
	virtual bool Serialize(iser::IArchive& archive) override;

	// reimplemented (istd::IChangeable)
	virtual int GetSupportedOperations() const override;
	virtual bool ResetData(CompatibilityMode mode = CM_WITHOUT_REFS) override;

protected:
	// reimplemented (icomp::CComponentBase)
	virtual void OnComponentCreated() override;
	virtual void OnComponentDestroyed() override;

	// reimplemented (imod::CSingleModelObserverBase)
	virtual void OnUpdate(const istd::IChangeable::ChangeSet& changeSet) override;

private:
	// Key: the service type ID and the operating system family.
	typedef QPair<QByteArray, QString> FolderKey;

	/**
		The folder of the versions of a service type for an operating system family, as it was last looked into.
	*/
	struct FolderState
	{
		// The folder of the versions that was looked into
		QString path;
		// Names of the folders found in it
		QStringList knownVersions;
		// New versions not seen on the versions page yet
		QStringList newVersions;

		bool operator==(const FolderState& other) const;
		bool operator!=(const FolderState& other) const;
	};

	typedef QMap<FolderKey, FolderState> FolderStates;

	/**
		The folders found in a folder of the versions.
	*/
	struct FolderContents
	{
		QString path;
		// The folder could be read (it may be a network share that is not reachable at the moment)
		bool isRead = false;
		QStringList versions;
	};

	typedef QMap<FolderKey, FolderContents> FolderContentsMap;

	/**
		Look into the folders of the versions on the thread of the looks (from any thread); a look asked for while
		another one waits is not repeated.
	*/
	void ScheduleCheck();

	/**
		Read the folders of the versions (the names of the folders in each of them).
	*/
	FolderContentsMap ReadFolders() const;

	/**
		Get the states after a look into the folders.
		\param addedVersions	the versions found new by this look, by folder.
	*/
	static FolderStates GetCheckedStates(
				const FolderStates& states,
				const FolderContentsMap& contents,
				QMap<FolderKey, QStringList>* addedVersionsPtr = nullptr);

	/**
		Forget the new versions of the service type as seen.
		\return	true if some were forgotten.
	*/
	static bool SetViewed(FolderStates& states, const QByteArray& serviceTypeId, const QString& operatingSystem);

	/**
		The names in the list that are also in the other list, in the order of the list.
	*/
	static QStringList GetIntersection(const QStringList& list, const QStringList& otherList);

	/**
		Whether the paths are the same: on Windows the case is ignored.
	*/
	static bool IsSamePath(const QString& path1, const QString& path2);

	/**
		Serialize a list of names as a multiple tag.
	*/
	static bool SerializeNames(
				iser::IArchive& archive,
				const QByteArray& listTagId,
				const QByteArray& listTagComment,
				const iser::CArchiveTag* parentTagPtr,
				QStringList& names);

private:
	I_REF(IServiceVersionFolders, m_serviceVersionFoldersCompPtr);
	I_REF(imod::IModel, m_serviceVersionFoldersModelCompPtr);
	I_REF(imtfile::IFileSystemStructureProvider, m_serviceVersionFileSystemCompPtr);
	I_ATTR(int, m_checkIntervalAttrPtr);

	// Created on the main thread: it asks for the looks into the folders.
	QTimer* m_checkTimerPtr;
	// The thread of the looks into the folders (one thread, kept alive)
	QThreadPool m_checkPool;
	// Set while a look waits for its turn
	QAtomicInt m_isCheckQueued;
	// Set while the component is alive: a queued look after its destruction is skipped.
	QAtomicInt m_isActive;

	// One look into the folders at a time.
	QMutex m_checkMutex;

	// The states are read and changed by the request handlers of all the worker threads and by the looks
	// into the folders. It is never held while the observers are notified (they store the states - Serialize).
	mutable QMutex m_mutex;
	FolderStates m_states;
};


} // namespace agentinodata


