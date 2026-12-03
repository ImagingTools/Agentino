// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#include <agentinogql/CSynchronizedTextParamComp.h>


// ACF includes
#include <iser/CArchiveTag.h>
#include <iser/IArchive.h>


namespace agentinogql
{


// public methods

// reimplemented (iprm::ITextParam)

QString CSynchronizedTextParamComp::GetText() const
{
	QMutexLocker locker(&m_textMutex);

	return m_text;
}


void CSynchronizedTextParamComp::SetText(const QString& /*text*/)
{
}


bool CSynchronizedTextParamComp::IsReadOnly() const
{
	return true;
}


// reimplemented (iser::ISerializable)

bool CSynchronizedTextParamComp::Serialize(iser::IArchive& archive)
{
	if (!archive.IsStoring()){
		return false;
	}

	static iser::CArchiveTag textTag("Text", "Text", iser::CArchiveTag::TT_LEAF);

	QString text = GetText();

	bool retVal = archive.BeginTag(textTag);
	retVal = retVal && archive.Process(text);
	retVal = retVal && archive.EndTag(textTag);

	return retVal;
}


// protected methods

// reimplemented (imod::CMultiModelDispatcherBase)

void CSynchronizedTextParamComp::OnModelChanged(int /*modelId*/, const istd::IChangeable::ChangeSet& /*changeSet*/)
{
	ReadSource();
}


// reimplemented (icomp::CComponentBase)

void CSynchronizedTextParamComp::OnComponentCreated()
{
	BaseClass::OnComponentCreated();

	ReadSource();

	if (m_sourceModelCompPtr.IsValid()){
		BaseClass2::RegisterModel(m_sourceModelCompPtr.GetPtr());
	}
}


void CSynchronizedTextParamComp::OnComponentDestroyed()
{
	BaseClass2::UnregisterAllModels();

	BaseClass::OnComponentDestroyed();
}


// private methods

void CSynchronizedTextParamComp::ReadSource()
{
	if (!m_sourceCompPtr.IsValid()){
		return;
	}

	// The source is read in the thread of its change; the lock guards the copy against its readers
	const QString text = m_sourceCompPtr->GetText();

	QMutexLocker locker(&m_textMutex);

	m_text = text;
}


} // namespace agentinogql


