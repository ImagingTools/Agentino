// SPDX-License-Identifier: LicenseRef-Agentino-Commercial
#include <agentinodata/CTopologyView.h>


// ACF includes
#include <istd/CChangeNotifier.h>
#include <istd/CClassInfo.h>
#include <iser/IArchive.h>
#include <iser/CPrimitiveTypesSerializer.h>


namespace agentinodata
{


// public static methods

QByteArray CTopologyView::GetTypeName()
{
	return istd::CClassInfo::GetName<CTopologyView>();
}


// public methods

CTopologyView::CTopologyView()
{
}


void CTopologyView::SetGroupIds(const QByteArrayList& groupIds)
{
	if (m_groupIds != groupIds){
		istd::CChangeNotifier changeNotifier(this);
		Q_UNUSED(changeNotifier);

		m_groupIds = groupIds;
	}
}


bool CTopologyView::GetNodePosition(const QByteArray& nodeId, i2d::CVector2d& position) const
{
	QMap<QByteArray, i2d::CVector2d>::const_iterator iter = m_nodePositions.constFind(nodeId);
	if (iter == m_nodePositions.constEnd()){
		return false;
	}

	position = iter.value();

	return true;
}


void CTopologyView::SetNodePosition(const QByteArray& nodeId, const i2d::CVector2d& position)
{
	QMap<QByteArray, i2d::CVector2d>::const_iterator iter = m_nodePositions.constFind(nodeId);
	if ((iter == m_nodePositions.constEnd()) || (iter.value() != position)){
		istd::CChangeNotifier changeNotifier(this);
		Q_UNUSED(changeNotifier);

		m_nodePositions.insert(nodeId, position);
	}
}


void CTopologyView::SetNodeIds(const QByteArrayList& nodeIds)
{
	if (m_nodeIds != nodeIds){
		istd::CChangeNotifier changeNotifier(this);
		Q_UNUSED(changeNotifier);

		m_nodeIds = nodeIds;
	}
}


void CTopologyView::SetLinkShapes(const LinkShapes& linkShapes)
{
	if (m_linkShapes != linkShapes){
		istd::CChangeNotifier changeNotifier(this);
		Q_UNUSED(changeNotifier);

		m_linkShapes = linkShapes;
	}
}


// reimplemented (iser::IObject)

QByteArray CTopologyView::GetFactoryId() const
{
	return GetTypeName();
}


// reimplemented (iser::ISerializable)

bool CTopologyView::Serialize(iser::IArchive& archive)
{
	istd::CChangeNotifier changeNotifier(archive.IsStoring()? nullptr: this, &GetAllChanges());
	Q_UNUSED(changeNotifier);

	// Positions are stored as parallel lists of node IDs and coordinates.
	QByteArrayList nodeIds;
	QList<double> positionsX;
	QList<double> positionsY;
	if (archive.IsStoring()){
		for (QMap<QByteArray, i2d::CVector2d>::const_iterator iter = m_nodePositions.constBegin(); iter != m_nodePositions.constEnd(); ++iter){
			nodeIds.append(iter.key());
			positionsX.append(iter.value().GetX());
			positionsY.append(iter.value().GetY());
		}
	}

	bool retVal = iser::CPrimitiveTypesSerializer::SerializeContainer(archive, m_groupIds, "Groups", "GroupId");
	retVal = retVal && iser::CPrimitiveTypesSerializer::SerializeContainer(archive, nodeIds, "PositionNodes", "NodeId");
	retVal = retVal && iser::CPrimitiveTypesSerializer::SerializeContainer(archive, positionsX, "PositionsX", "X");
	retVal = retVal && iser::CPrimitiveTypesSerializer::SerializeContainer(archive, positionsY, "PositionsY", "Y");
	retVal = retVal && iser::CPrimitiveTypesSerializer::SerializeContainer(archive, m_nodeIds, "Nodes", "NodeId");

	if (retVal && !archive.IsStoring()){
		if ((nodeIds.count() != positionsX.count()) || (nodeIds.count() != positionsY.count())){
			return false;
		}

		m_nodePositions.clear();
		for (int i = 0; i < nodeIds.count(); ++i){
			m_nodePositions.insert(nodeIds[i], i2d::CVector2d(positionsX[i], positionsY[i]));
		}
	}

	// The shapes of the links were added later: a view stored before has none of them. The compact
	// XML archive finds the tags by name, a missing tag leaves the archive unchanged.
	if (retVal){
		if (archive.IsStoring()){
			retVal = SerializeLinkShapes(archive);
		}
		else if (!SerializeLinkShapes(archive)){
			m_linkShapes.clear();
		}
	}

	return retVal;
}


// reimplemented (istd::IChangeable)

int CTopologyView::GetSupportedOperations() const
{
	return SO_COPY | SO_CLONE | SO_COMPARE | SO_RESET;
}


bool CTopologyView::CopyFrom(const IChangeable& object, CompatibilityMode /*mode*/)
{
	const CTopologyView* viewPtr = dynamic_cast<const CTopologyView*>(&object);
	if (viewPtr != nullptr){
		istd::CChangeNotifier changeNotifier(this);
		Q_UNUSED(changeNotifier);

		m_groupIds = viewPtr->m_groupIds;
		m_nodePositions = viewPtr->m_nodePositions;
		m_nodeIds = viewPtr->m_nodeIds;
		m_linkShapes = viewPtr->m_linkShapes;

		return true;
	}

	return false;
}


bool CTopologyView::IsEqual(const istd::IChangeable& object) const
{
	const CTopologyView* viewPtr = dynamic_cast<const CTopologyView*>(&object);
	if (viewPtr != nullptr){
		return		(m_groupIds == viewPtr->m_groupIds) &&
					(m_nodePositions == viewPtr->m_nodePositions) &&
					(m_nodeIds == viewPtr->m_nodeIds) &&
					(m_linkShapes == viewPtr->m_linkShapes);
	}

	return false;
}


istd::IChangeableUniquePtr CTopologyView::CloneMe(CompatibilityMode mode) const
{
	istd::IChangeableUniquePtr clonePtr(new CTopologyView);
	if (clonePtr->CopyFrom(*this, mode)){
		return clonePtr;
	}

	return istd::IChangeableUniquePtr();
}


bool CTopologyView::ResetData(CompatibilityMode /*mode*/)
{
	istd::CChangeNotifier changeNotifier(this);
	Q_UNUSED(changeNotifier);

	m_groupIds.clear();
	m_nodePositions.clear();
	m_nodeIds.clear();
	m_linkShapes.clear();

	return true;
}


// protected methods

bool CTopologyView::SerializeLinkShapes(iser::IArchive& archive)
{
	// The shapes are stored as parallel lists. The coordinates of all links are stored in one list,
	// the number of the coordinates of each link in another one.
	QByteArrayList fromIds;
	QByteArrayList toIds;
	QByteArrayList startSides;
	QByteArrayList endSides;
	QList<int> coordinateCounts;
	QList<double> coordinates;
	if (archive.IsStoring()){
		for (const LinkShape& linkShape : m_linkShapes){
			fromIds.append(linkShape.fromId);
			toIds.append(linkShape.toId);
			startSides.append(linkShape.startSide);
			endSides.append(linkShape.endSide);
			coordinateCounts.append(linkShape.coordinates.count());
			coordinates.append(linkShape.coordinates);
		}
	}

	bool retVal = iser::CPrimitiveTypesSerializer::SerializeContainer(archive, fromIds, "LinkShapeFromIds", "NodeId");
	retVal = retVal && iser::CPrimitiveTypesSerializer::SerializeContainer(archive, toIds, "LinkShapeToIds", "NodeId");
	retVal = retVal && iser::CPrimitiveTypesSerializer::SerializeContainer(archive, startSides, "LinkShapeStartSides", "Side");
	retVal = retVal && iser::CPrimitiveTypesSerializer::SerializeContainer(archive, endSides, "LinkShapeEndSides", "Side");
	retVal = retVal && iser::CPrimitiveTypesSerializer::SerializeContainer(archive, coordinateCounts, "LinkShapeCoordinateCounts", "Count");
	retVal = retVal && iser::CPrimitiveTypesSerializer::SerializeContainer(archive, coordinates, "LinkShapeCoordinates", "Coordinate");

	if (retVal && !archive.IsStoring()){
		const int count = fromIds.count();
		if ((toIds.count() != count) || (startSides.count() != count) || (endSides.count() != count) || (coordinateCounts.count() != count)){
			return false;
		}

		LinkShapes linkShapes;
		int offset = 0;
		for (int i = 0; i < count; ++i){
			const int coordinateCount = coordinateCounts[i];
			if ((coordinateCount < 0) || (offset + coordinateCount > coordinates.count())){
				return false;
			}

			LinkShape linkShape;
			linkShape.fromId = fromIds[i];
			linkShape.toId = toIds[i];
			linkShape.startSide = startSides[i];
			linkShape.endSide = endSides[i];
			linkShape.coordinates = coordinates.mid(offset, coordinateCount);
			linkShapes.append(linkShape);

			offset += coordinateCount;
		}

		m_linkShapes = linkShapes;
	}

	return retVal;
}


} // namespace agentinodata


