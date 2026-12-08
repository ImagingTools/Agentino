// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#include <agentinodata/CServiceVersionUpdatesComp.h>


// Qt includes
#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QMetaObject>
#include <QtCore/QMutexLocker>
#include <QtCore/QThread>
#include <QtCore/QTimer>

// ACF includes
#include <istd/CChangeNotifier.h>
#include <iser/IArchive.h>


namespace agentinodata
{


static const int s_defaultCheckInterval = 300;


// public methods

CServiceVersionUpdatesComp::CServiceVersionUpdatesComp()
	:m_checkTimerPtr(nullptr),
	m_isActive(0),
	m_isCheckQueued(0)
{
	// One look at a time, on a thread that stays: it keeps its network access to the version repository.
	m_checkPool.setMaxThreadCount(1);
	m_checkPool.setExpiryTimeout(-1);
}


// reimplemented (agentinodata::IServiceVersionUpdates)

QList<IServiceVersionUpdates::ServiceUpdate> CServiceVersionUpdatesComp::GetServiceUpdates() const
{
	QMutexLocker locker(&m_mutex);

	QList<ServiceUpdate> retVal;
	for (FolderStates::ConstIterator iter = m_states.constBegin(); iter != m_states.constEnd(); ++iter){
		const FolderState& state = iter.value();
		if (state.newVersions.isEmpty()){
			continue;
		}

		ServiceUpdate update;
		update.serviceTypeId = iter.key().first;
		update.operatingSystem = iter.key().second;
		update.newVersions = state.newVersions;

		retVal << update;
	}

	return retVal;
}


void CServiceVersionUpdatesComp::SetUpdatesViewed(const QByteArray& serviceTypeId, const QString& operatingSystem)
{
	if (serviceTypeId.isEmpty()){
		return;
	}

	{
		QMutexLocker locker(&m_mutex);

		FolderStates states = m_states;
		if (!SetViewed(states, serviceTypeId, operatingSystem)){
			return;
		}
	}

	// The notifier is declared before the locker: the mutex is released before the observers are notified.
	istd::CChangeNotifier changeNotifier(this);
	QMutexLocker locker(&m_mutex);

	SetViewed(m_states, serviceTypeId, operatingSystem);
}


void CServiceVersionUpdatesComp::CheckUpdates()
{
	QMutexLocker checkLocker(&m_checkMutex);

	// The folders are read without the mutex: a folder on a network share may take a while.
	const FolderContentsMap contents = ReadFolders();

	{
		QMutexLocker locker(&m_mutex);

		if (GetCheckedStates(m_states, contents) == m_states){
			return;
		}
	}

	// The states are taken again under the mutex: a request may have changed them meanwhile.
	QMap<FolderKey, QStringList> addedVersions;
	{
		istd::CChangeNotifier changeNotifier(this);
		QMutexLocker locker(&m_mutex);

		m_states = GetCheckedStates(m_states, contents, &addedVersions);
	}

	for (QMap<FolderKey, QStringList>::ConstIterator iter = addedVersions.constBegin(); iter != addedVersions.constEnd(); ++iter){
		SendInfoMessage(
					0,
					QStringLiteral("New versions of the service type '%1' (%2) in '%3': %4")
								.arg(QString::fromUtf8(iter.key().first),
									iter.key().second,
									QDir::toNativeSeparators(contents.value(iter.key()).path),
									iter.value().join(QStringLiteral(", "))),
					"CServiceVersionUpdatesComp");
	}
}


// reimplemented (iser::ISerializable)

bool CServiceVersionUpdatesComp::Serialize(iser::IArchive& archive)
{
	istd::CChangeNotifier changeNotifier(archive.IsStoring() ? nullptr : this, &GetAllChanges());
	Q_UNUSED(changeNotifier);

	iser::CArchiveTag foldersTag("Folders", "Folders of the versions of the services as they were last looked into", iser::CArchiveTag::TT_MULTIPLE);
	iser::CArchiveTag folderTag("Folder", "Folder of the versions of a service type for an operating system", iser::CArchiveTag::TT_GROUP, &foldersTag);
	iser::CArchiveTag serviceTypeIdTag("ServiceTypeId", "Service type ID", iser::CArchiveTag::TT_LEAF, &folderTag);
	iser::CArchiveTag operatingSystemTag("OperatingSystem", "Operating system family", iser::CArchiveTag::TT_LEAF, &folderTag);
	iser::CArchiveTag pathTag("Path", "Path of the folder", iser::CArchiveTag::TT_LEAF, &folderTag);

	// The archive works on a copy: the mutex is not held while the archive is written or read.
	FolderStates states;
	if (archive.IsStoring()){
		QMutexLocker locker(&m_mutex);

		states = m_states;
	}

	int foldersCount = states.count();

	bool retVal = archive.BeginMultiTag(foldersTag, folderTag, foldersCount);
	if (!retVal){
		return false;
	}

	if (archive.IsStoring()){
		for (FolderStates::ConstIterator iter = states.constBegin(); iter != states.constEnd(); ++iter){
			QByteArray serviceTypeId = iter.key().first;
			QString operatingSystem = iter.key().second;
			FolderState state = iter.value();

			retVal = retVal && archive.BeginTag(folderTag);

			retVal = retVal && archive.BeginTag(serviceTypeIdTag);
			retVal = retVal && archive.Process(serviceTypeId);
			retVal = retVal && archive.EndTag(serviceTypeIdTag);

			retVal = retVal && archive.BeginTag(operatingSystemTag);
			retVal = retVal && archive.Process(operatingSystem);
			retVal = retVal && archive.EndTag(operatingSystemTag);

			retVal = retVal && archive.BeginTag(pathTag);
			retVal = retVal && archive.Process(state.path);
			retVal = retVal && archive.EndTag(pathTag);

			retVal = retVal && SerializeNames(archive, "KnownVersions", "Folders found in the folder", &folderTag, state.knownVersions);
			retVal = retVal && SerializeNames(archive, "NewVersions", "New versions not seen on the versions page yet", &folderTag, state.newVersions);

			retVal = retVal && archive.EndTag(folderTag);
		}
	}
	else{
		for (int i = 0; i < foldersCount; ++i){
			QByteArray serviceTypeId;
			QString operatingSystem;
			FolderState state;

			retVal = retVal && archive.BeginTag(folderTag);

			retVal = retVal && archive.BeginTag(serviceTypeIdTag);
			retVal = retVal && archive.Process(serviceTypeId);
			retVal = retVal && archive.EndTag(serviceTypeIdTag);

			retVal = retVal && archive.BeginTag(operatingSystemTag);
			retVal = retVal && archive.Process(operatingSystem);
			retVal = retVal && archive.EndTag(operatingSystemTag);

			retVal = retVal && archive.BeginTag(pathTag);
			retVal = retVal && archive.Process(state.path);
			retVal = retVal && archive.EndTag(pathTag);

			retVal = retVal && SerializeNames(archive, "KnownVersions", "Folders found in the folder", &folderTag, state.knownVersions);
			// The tag "NewAddDialogVersions" of the former versions is ignored (the tags are found by their names).
			retVal = retVal && SerializeNames(archive, "NewVersions", "New versions not seen on the versions page yet", &folderTag, state.newVersions);

			retVal = retVal && archive.EndTag(folderTag);

			if (retVal && !serviceTypeId.isEmpty() && !state.path.isEmpty()){
				states[FolderKey(serviceTypeId, operatingSystem)] = state;
			}
		}

		QMutexLocker locker(&m_mutex);

		m_states = states;
	}

	retVal = retVal && archive.EndTag(foldersTag);

	return retVal;
}


// reimplemented (istd::IChangeable)

int CServiceVersionUpdatesComp::GetSupportedOperations() const
{
	return SO_RESET;
}


bool CServiceVersionUpdatesComp::ResetData(CompatibilityMode /*mode*/)
{
	istd::CChangeNotifier changeNotifier(this);
	QMutexLocker locker(&m_mutex);

	m_states.clear();

	return true;
}


// protected methods

// reimplemented (icomp::CComponentBase)

void CServiceVersionUpdatesComp::OnComponentCreated()
{
	BaseClass::OnComponentCreated();

	m_isActive.storeRelease(1);

	// The folders are looked into on the main thread (its event loop runs the timer), whatever thread
	// the component is created on.
	QCoreApplication* applicationPtr = QCoreApplication::instance();
	if (applicationPtr != nullptr && thread() != applicationPtr->thread()){
		moveToThread(applicationPtr->thread());
	}

	// The timer is created on the main thread. The first look is made once the event loop runs: after the
	// persistence of the component has restored the state of the last start.
	QMetaObject::invokeMethod(this, [this](){
		if (!m_isActive.loadAcquire()){
			return;
		}

		if (m_checkTimerPtr == nullptr){
			m_checkTimerPtr = new QTimer(this);

			connect(m_checkTimerPtr, &QTimer::timeout, this, [this](){
				ScheduleCheck();
			});
		}

		int checkInterval = m_checkIntervalAttrPtr.IsValid() ? *m_checkIntervalAttrPtr : s_defaultCheckInterval;
		if (checkInterval <= 0){
			checkInterval = s_defaultCheckInterval;
		}

		m_checkTimerPtr->start(checkInterval * 1000);

		ScheduleCheck();
	}, Qt::QueuedConnection);

	// A folder of the versions is set or changed: it is looked into at once (the folders found in a new
	// folder are not new).
	if (m_serviceVersionFoldersModelCompPtr.IsValid()){
		m_serviceVersionFoldersModelCompPtr->AttachObserver(this);
	}
}


void CServiceVersionUpdatesComp::OnComponentDestroyed()
{
	m_isActive.storeRelease(0);

	EnsureModelDetached();

	if (m_checkTimerPtr != nullptr && m_checkTimerPtr->thread() == QThread::currentThread()){
		m_checkTimerPtr->stop();
	}

	// A look waiting for its turn is dropped, a running one is waited for.
	m_checkPool.clear();
	m_checkPool.waitForDone();

	BaseClass::OnComponentDestroyed();
}


// reimplemented (imod::CSingleModelObserverBase)

void CServiceVersionUpdatesComp::OnUpdate(const istd::IChangeable::ChangeSet& /*changeSet*/)
{
	// The folders are changed by a request on a worker thread: they are looked into on the thread of the looks.
	ScheduleCheck();
}


// private methods

void CServiceVersionUpdatesComp::ScheduleCheck()
{
	if (!m_isActive.loadAcquire()){
		return;
	}

	// A look waits for its turn already: it sees the changes this one is asked for.
	if (!m_isCheckQueued.testAndSetOrdered(0, 1)){
		return;
	}

	m_checkPool.start([this](){
		m_isCheckQueued.storeRelease(0);

		if (m_isActive.loadAcquire()){
			CheckUpdates();
		}
	});
}


CServiceVersionUpdatesComp::FolderContentsMap CServiceVersionUpdatesComp::ReadFolders() const
{
	FolderContentsMap retVal;

	if (!m_serviceVersionFoldersCompPtr.IsValid()){
		return retVal;
	}

	const QList<IServiceVersionFolders::ServiceFolder> folders = m_serviceVersionFoldersCompPtr->GetServiceFolders();
	for (const IServiceVersionFolders::ServiceFolder& folder : folders){
		FolderContents contents;
		contents.path = folder.path;

		if (!folder.path.isEmpty()){
			const QDir dir(folder.path);
			if (dir.exists()){
				// A folder on the disk of this server
				contents.isRead = dir.isReadable();
				if (contents.isRead){
					contents.versions = dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::IgnoreCase);
				}
			}
			else if (m_serviceVersionFileSystemCompPtr.IsValid()){
				// A folder of the version repository (not reachable at the moment: not read, its state is kept)
				imtfile::IFileSystemStructureProvider::FileSystemQuery query;
				query.path = folder.path;

				imtfile::IFileSystemStructureProvider::FileSystemListing listing;
				QString error;
				contents.isRead = m_serviceVersionFileSystemCompPtr->GetEntries(query, listing, error);
				if (contents.isRead){
					for (const imtfile::IFileSystemStructureProvider::FileSystemEntry& entry : listing.entries){
						if (entry.type == imtfile::IFileSystemStructureProvider::FileSystemEntry::Type::Dir){
							contents.versions << entry.name;
						}
					}

					contents.versions.sort(Qt::CaseInsensitive);
				}
			}
		}

		retVal.insert(FolderKey(folder.serviceTypeId, folder.operatingSystem), contents);
	}

	return retVal;
}


CServiceVersionUpdatesComp::FolderStates CServiceVersionUpdatesComp::GetCheckedStates(
			const FolderStates& states,
			const FolderContentsMap& contents,
			QMap<FolderKey, QStringList>* addedVersionsPtr)
{
	// The folders of the versions that are no longer set are forgotten.
	FolderStates retVal;

	for (FolderContentsMap::ConstIterator iter = contents.constBegin(); iter != contents.constEnd(); ++iter){
		const FolderKey& key = iter.key();
		const FolderContents& folderContents = iter.value();

		const FolderStates::ConstIterator stateIter = states.constFind(key);
		const bool isKnownFolder = (stateIter != states.constEnd()) && IsSamePath(stateIter.value().path, folderContents.path);

		if (!folderContents.isRead){
			// Not readable at the moment (e.g. a network share): the state is kept until it is read again.
			if (isKnownFolder){
				retVal.insert(key, stateIter.value());
			}

			continue;
		}

		if (!isKnownFolder){
			// Looked into for the first time (or another folder is set): the versions found are not new.
			FolderState state;
			state.path = folderContents.path;
			state.knownVersions = folderContents.versions;

			retVal.insert(key, state);

			continue;
		}

		FolderState state = stateIter.value();

		QStringList addedVersions;
		for (const QString& version : folderContents.versions){
			if (!state.knownVersions.contains(version)){
				addedVersions << version;
			}
		}

		// The new versions whose folders are gone are no longer new; the new versions were known before,
		// so the added ones are not among them.
		state.path = folderContents.path;
		state.newVersions = GetIntersection(state.newVersions, folderContents.versions) + addedVersions;
		state.knownVersions = folderContents.versions;

		retVal.insert(key, state);

		if (addedVersionsPtr != nullptr && !addedVersions.isEmpty()){
			addedVersionsPtr->insert(key, addedVersions);
		}
	}

	return retVal;
}


bool CServiceVersionUpdatesComp::SetViewed(FolderStates& states, const QByteArray& serviceTypeId, const QString& operatingSystem)
{
	bool retVal = false;

	for (FolderStates::Iterator iter = states.begin(); iter != states.end(); ++iter){
		if (iter.key().first != serviceTypeId){
			continue;
		}

		if (!operatingSystem.isEmpty() && iter.key().second != operatingSystem){
			continue;
		}

		FolderState& state = iter.value();

		if (!state.newVersions.isEmpty()){
			state.newVersions.clear();

			retVal = true;
		}
	}

	return retVal;
}


QStringList CServiceVersionUpdatesComp::GetIntersection(const QStringList& list, const QStringList& otherList)
{
	QStringList retVal;
	for (const QString& name : list){
		if (otherList.contains(name)){
			retVal << name;
		}
	}

	return retVal;
}


bool CServiceVersionUpdatesComp::IsSamePath(const QString& path1, const QString& path2)
{
#ifdef Q_OS_WIN
	const Qt::CaseSensitivity caseSensitivity = Qt::CaseInsensitive;
#else
	const Qt::CaseSensitivity caseSensitivity = Qt::CaseSensitive;
#endif

	return QDir::cleanPath(QDir::fromNativeSeparators(path1)).compare(QDir::cleanPath(QDir::fromNativeSeparators(path2)), caseSensitivity) == 0;
}


bool CServiceVersionUpdatesComp::SerializeNames(
			iser::IArchive& archive,
			const QByteArray& listTagId,
			const QByteArray& listTagComment,
			const iser::CArchiveTag* parentTagPtr,
			QStringList& names)
{
	iser::CArchiveTag listTag(listTagId, listTagComment, iser::CArchiveTag::TT_MULTIPLE, parentTagPtr);
	iser::CArchiveTag nameTag("Version", "Name of the folder of a version", iser::CArchiveTag::TT_LEAF, &listTag);

	const bool isStoring = archive.IsStoring();

	int namesCount = names.count();

	bool retVal = archive.BeginMultiTag(listTag, nameTag, namesCount);
	if (!retVal){
		return false;
	}

	if (!isStoring){
		names.clear();
	}

	for (int i = 0; i < namesCount; ++i){
		QString name = isStoring ? names[i] : QString();

		retVal = retVal && archive.BeginTag(nameTag);
		retVal = retVal && archive.Process(name);
		retVal = retVal && archive.EndTag(nameTag);

		if (!isStoring && retVal){
			names << name;
		}
	}

	retVal = retVal && archive.EndTag(listTag);

	return retVal;
}


// public methods of the embedded struct FolderState

bool CServiceVersionUpdatesComp::FolderState::operator==(const FolderState& other) const
{
	return (path == other.path)
				&& (knownVersions == other.knownVersions)
				&& (newVersions == other.newVersions);
}


bool CServiceVersionUpdatesComp::FolderState::operator!=(const FolderState& other) const
{
	return !operator==(other);
}


} // namespace agentinodata


