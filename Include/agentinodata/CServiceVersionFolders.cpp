// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#include <agentinodata/CServiceVersionFolders.h>


// Qt includes
#include <QtCore/QMutexLocker>

// ACF includes
#include <istd/CChangeNotifier.h>
#include <iser/IArchive.h>
#include <iser/CArchiveTag.h>


namespace agentinodata
{


// public methods

// reimplemented (agentinodata::IServiceVersionFolders)

QList<IServiceVersionFolders::ServiceFolder> CServiceVersionFolders::GetServiceFolders() const
{
	QMutexLocker locker(&m_mutex);

	QList<ServiceFolder> retVal;
	for (Folders::ConstIterator iter = m_folders.constBegin(); iter != m_folders.constEnd(); ++iter){
		ServiceFolder folder;
		folder.serviceTypeId = iter.key().first;
		folder.operatingSystem = iter.key().second;
		folder.path = iter.value();

		retVal << folder;
	}

	return retVal;
}


QString CServiceVersionFolders::GetServiceFolder(const QByteArray& serviceTypeId, const QString& operatingSystem) const
{
	QMutexLocker locker(&m_mutex);

	return m_folders.value(FolderKey(serviceTypeId, operatingSystem));
}


void CServiceVersionFolders::SetServiceFolder(const QByteArray& serviceTypeId, const QString& operatingSystem, const QString& path)
{
	const FolderKey key(serviceTypeId, operatingSystem);

	{
		QMutexLocker locker(&m_mutex);

		const bool isChanged = path.isEmpty() ? m_folders.contains(key) : m_folders.value(key) != path;
		if (!isChanged){
			return;
		}
	}

	// The notifier is declared before the locker: the mutex is released before the observers are notified.
	istd::CChangeNotifier changeNotifier(this);
	QMutexLocker locker(&m_mutex);

	if (path.isEmpty()){
		m_folders.remove(key);
	}
	else{
		m_folders[key] = path;
	}
}


// reimplemented (iser::ISerializable)

bool CServiceVersionFolders::Serialize(iser::IArchive& archive)
{
	istd::CChangeNotifier changeNotifier(archive.IsStoring() ? nullptr : this, &GetAllChanges());
	Q_UNUSED(changeNotifier);

	iser::CArchiveTag foldersTag("Folders", "Folders of the service versions", iser::CArchiveTag::TT_MULTIPLE);
	iser::CArchiveTag folderTag("Folder", "Folder of the versions of a service type for an operating system", iser::CArchiveTag::TT_GROUP, &foldersTag);
	iser::CArchiveTag serviceTypeIdTag("ServiceTypeId", "Service type ID", iser::CArchiveTag::TT_LEAF, &folderTag);
	iser::CArchiveTag operatingSystemTag("OperatingSystem", "Operating system family", iser::CArchiveTag::TT_LEAF, &folderTag);
	iser::CArchiveTag pathTag("Path", "Path of the folder", iser::CArchiveTag::TT_LEAF, &folderTag);

	// The archive works on a copy: the mutex is not held while the archive is written or read.
	Folders folders;
	if (archive.IsStoring()){
		QMutexLocker locker(&m_mutex);

		folders = m_folders;
	}

	int foldersCount = folders.count();

	bool retVal = archive.BeginMultiTag(foldersTag, folderTag, foldersCount);
	if (!retVal){
		return false;
	}

	if (archive.IsStoring()){
		for (Folders::ConstIterator iter = folders.constBegin(); iter != folders.constEnd(); ++iter){
			QByteArray serviceTypeId = iter.key().first;
			QString operatingSystem = iter.key().second;
			QString path = iter.value();

			retVal = retVal && archive.BeginTag(folderTag);

			retVal = retVal && archive.BeginTag(serviceTypeIdTag);
			retVal = retVal && archive.Process(serviceTypeId);
			retVal = retVal && archive.EndTag(serviceTypeIdTag);

			retVal = retVal && archive.BeginTag(operatingSystemTag);
			retVal = retVal && archive.Process(operatingSystem);
			retVal = retVal && archive.EndTag(operatingSystemTag);

			retVal = retVal && archive.BeginTag(pathTag);
			retVal = retVal && archive.Process(path);
			retVal = retVal && archive.EndTag(pathTag);

			retVal = retVal && archive.EndTag(folderTag);
		}
	}
	else{
		for (int i = 0; i < foldersCount; ++i){
			QByteArray serviceTypeId;
			QString operatingSystem;
			QString path;

			retVal = retVal && archive.BeginTag(folderTag);

			retVal = retVal && archive.BeginTag(serviceTypeIdTag);
			retVal = retVal && archive.Process(serviceTypeId);
			retVal = retVal && archive.EndTag(serviceTypeIdTag);

			retVal = retVal && archive.BeginTag(operatingSystemTag);
			retVal = retVal && archive.Process(operatingSystem);
			retVal = retVal && archive.EndTag(operatingSystemTag);

			retVal = retVal && archive.BeginTag(pathTag);
			retVal = retVal && archive.Process(path);
			retVal = retVal && archive.EndTag(pathTag);

			retVal = retVal && archive.EndTag(folderTag);

			if (retVal && !path.isEmpty()){
				folders[FolderKey(serviceTypeId, operatingSystem)] = path;
			}
		}

		QMutexLocker locker(&m_mutex);

		m_folders = folders;
	}

	retVal = retVal && archive.EndTag(foldersTag);

	return retVal;
}


// reimplemented (istd::IChangeable)

int CServiceVersionFolders::GetSupportedOperations() const
{
	return SO_COPY | SO_CLONE | SO_COMPARE | SO_RESET;
}


bool CServiceVersionFolders::CopyFrom(const IChangeable& object, CompatibilityMode /*mode*/)
{
	const CServiceVersionFolders* sourcePtr = dynamic_cast<const CServiceVersionFolders*>(&object);
	if (sourcePtr != nullptr){
		const Folders folders = sourcePtr->GetFolders();

		istd::CChangeNotifier changeNotifier(this);
		QMutexLocker locker(&m_mutex);

		m_folders = folders;

		return true;
	}

	return false;
}


bool CServiceVersionFolders::IsEqual(const istd::IChangeable& object) const
{
	const CServiceVersionFolders* sourcePtr = dynamic_cast<const CServiceVersionFolders*>(&object);
	if (sourcePtr != nullptr){
		// The folders of each object are taken under its own mutex: no two mutexes are held at once.
		return GetFolders() == sourcePtr->GetFolders();
	}

	return false;
}


istd::IChangeableUniquePtr CServiceVersionFolders::CloneMe(CompatibilityMode mode) const
{
	istd::IChangeableUniquePtr clonePtr(new CServiceVersionFolders);
	if (clonePtr->CopyFrom(*this, mode)){
		return clonePtr;
	}

	return nullptr;
}


bool CServiceVersionFolders::ResetData(CompatibilityMode /*mode*/)
{
	istd::CChangeNotifier changeNotifier(this);
	QMutexLocker locker(&m_mutex);

	m_folders.clear();

	return true;
}


// protected methods

CServiceVersionFolders::Folders CServiceVersionFolders::GetFolders() const
{
	QMutexLocker locker(&m_mutex);

	return m_folders;
}


} // namespace agentinodata


