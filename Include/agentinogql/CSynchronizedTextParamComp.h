// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// Qt includes
#include <QtCore/QMutex>

// ACF includes
#include <icomp/CComponentBase.h>
#include <imod/CMultiModelDispatcherBase.h>
#include <imod/IModel.h>
#include <iprm/ITextParam.h>


namespace agentinogql
{


/**
	Copy of a text parameter of the settings for the readers in the worker threads of the server.

	A parameter of the settings does not guard its value: a request that reads it in a worker thread while the settings are
	changed in another thread could read a text that is being replaced. The copy takes the text of 'Source' when the source
	changes, in the thread of the change, and gives it out under a lock of its own. It is read-only: the settings are changed
	in the source.
*/
class CSynchronizedTextParamComp:
			public icomp::CComponentBase,
			private imod::CMultiModelDispatcherBase,
			virtual public iprm::ITextParam
{
public:
	typedef icomp::CComponentBase BaseClass;
	typedef imod::CMultiModelDispatcherBase BaseClass2;

	I_BEGIN_COMPONENT(CSynchronizedTextParamComp);
		I_REGISTER_INTERFACE(iprm::ITextParam);
		I_REGISTER_INTERFACE(iser::ISerializable);
		I_ASSIGN(m_sourceCompPtr, "Source", "Text parameter of the settings the copy is taken from", true, "Source");
		I_ASSIGN_TO(m_sourceModelCompPtr, m_sourceCompPtr, true);
	I_END_COMPONENT;

	// reimplemented (iprm::ITextParam)
	virtual QString GetText() const override;
	/**
		Does nothing: the copy is read-only.
	*/
	virtual void SetText(const QString& text) override;
	virtual bool IsReadOnly() const override;

	// reimplemented (iser::ISerializable)
	/**
		Stores the text; a read-only copy is not loaded.
	*/
	virtual bool Serialize(iser::IArchive& archive) override;

protected:
	// reimplemented (imod::CMultiModelDispatcherBase)
	virtual void OnModelChanged(int modelId, const istd::IChangeable::ChangeSet& changeSet) override;

	// reimplemented (icomp::CComponentBase)
	virtual void OnComponentCreated() override;
	virtual void OnComponentDestroyed() override;

private:
	void ReadSource();

private:
	I_REF(iprm::ITextParam, m_sourceCompPtr);
	I_REF(imod::IModel, m_sourceModelCompPtr);

	mutable QMutex m_textMutex;
	QString m_text;
};


} // namespace agentinogql
