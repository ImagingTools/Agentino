// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#pragma once


// Qt includes
#include <QtCore/QByteArrayList>
#include <QtCore/QMap>

// ACF includes
#include <iser/IObject.h>
#include <i2d/CVector2d.h>


namespace agentinodata
{


/**
	User-defined view of the service topology: a way to group the topology nodes independently
	of agents. The view holds the IDs of its groups (agentinodata::CTopologyGroup elements of the
	same topology collection), the IDs of the services shown in it, the positions of the services
	on its scheme and the shapes of the links changed by the user.
	The display name of the view is the element name in the topology collection.
*/
class CTopologyView: virtual public iser::IObject
{
public:
	/**
		Shape of a link changed by the user: the link leaves the node fromId across its side startSide
		and enters the node toId across its side endSide ("left", "right", "top", "bottom"). The link is
		a chain of horizontal and vertical segments in turn; coordinates are the positions of its inner
		segments (x of a vertical, y of a horizontal segment).
	*/
	struct LinkShape
	{
		QByteArray fromId;
		QByteArray toId;
		QByteArray startSide;
		QByteArray endSide;
		QList<double> coordinates;

		bool operator==(const LinkShape& other) const
		{
			return		(fromId == other.fromId) &&
						(toId == other.toId) &&
						(startSide == other.startSide) &&
						(endSide == other.endSide) &&
						(coordinates == other.coordinates);
		}
	};

	typedef QList<LinkShape> LinkShapes;

	static QByteArray GetTypeName();

	CTopologyView();

	/**
		Get IDs of the groups belonging to the view.
	*/
	const QByteArrayList& GetGroupIds() const;

	/**
		Set IDs of the groups belonging to the view.
	*/
	void SetGroupIds(const QByteArrayList& groupIds);

	/**
		Get the position of the node on the scheme of the view.
		\return false if no position is stored for the node.
	*/
	bool GetNodePosition(const QByteArray& nodeId, i2d::CVector2d& position) const;

	/**
		Set the position of the node on the scheme of the view.
	*/
	void SetNodePosition(const QByteArray& nodeId, const i2d::CVector2d& position);

	/**
		Get IDs of the services shown in the view. A new view is empty: services are added to it
		explicitly; the other services are not shown in the view.
	*/
	const QByteArrayList& GetNodeIds() const;

	/**
		Set IDs of the services shown in the view.
	*/
	void SetNodeIds(const QByteArrayList& nodeIds);

	/**
		Get the shapes of the links changed by the user; the other links are routed automatically.
	*/
	const LinkShapes& GetLinkShapes() const;

	/**
		Set the shapes of the links changed by the user.
	*/
	void SetLinkShapes(const LinkShapes& linkShapes);

	// reimplemented (iser::IObject)
	virtual QByteArray GetFactoryId() const override;

	// reimplemented (iser::ISerializable)
	virtual bool Serialize(iser::IArchive& archive) override;

	// reimplemented (istd::IChangeable)
	virtual int GetSupportedOperations() const override;
	virtual bool CopyFrom(const IChangeable& object, CompatibilityMode mode = CM_WITHOUT_REFS) override;
	virtual bool IsEqual(const istd::IChangeable& object) const override;
	virtual istd::TUniqueInterfacePtr<istd::IChangeable> CloneMe(CompatibilityMode mode = CM_WITHOUT_REFS) const override;
	virtual bool ResetData(CompatibilityMode mode = CM_WITHOUT_REFS) override;

protected:
	bool SerializeLinkShapes(iser::IArchive& archive);

	QByteArrayList m_groupIds;
	QMap<QByteArray, i2d::CVector2d> m_nodePositions;
	QByteArrayList m_nodeIds;
	LinkShapes m_linkShapes;
};


// public inline methods

inline const QByteArrayList& CTopologyView::GetGroupIds() const
{
	return m_groupIds;
}


inline const QByteArrayList& CTopologyView::GetNodeIds() const
{
	return m_nodeIds;
}


inline const CTopologyView::LinkShapes& CTopologyView::GetLinkShapes() const
{
	return m_linkShapes;
}


} // namespace agentinodata


