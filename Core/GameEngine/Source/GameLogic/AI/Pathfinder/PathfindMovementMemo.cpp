/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2026 TheSuperHackers
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

#include "PreRTS.h"
#include "GameLogic/Pathfinder/PathfindMovementMemo.h"

#include "GameLogic/GameLogic.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Object.h"
#include "GameLogic/Pathfinder/PathfindConstants.h"

PathfindMovementMemo::PathfindMovementMemo()
	: m_obj(nullptr)
	, m_radius(0)
	, m_centerInCell(false)
	, m_height(0)
	, m_cellCount(0)
	, m_cells(nullptr)
	, m_searchNumber(0)
	, m_isLogging(false)
{
	m_extent.lo.x = m_extent.lo.y = m_extent.hi.x = m_extent.hi.y = 0;
	memset(m_units, 0, sizeof(m_units));
	memset(&m_unitInfo, 0, sizeof(m_unitInfo));
}

PathfindMovementMemo::~PathfindMovementMemo()
{
	reset();
}

void PathfindMovementMemo::reset()
{
	delete[] m_cells;
	m_cells = nullptr;
	m_cellCount = 0;
	m_obj = nullptr;
}

void PathfindMovementMemo::begin(const Object *obj, const IRegion2D &extent, Int radius, Bool centerInCell)
{
	m_obj = obj;
	m_radius = radius;
	m_centerInCell = (centerInCell != 0);
	m_extent = extent;
	m_height = extent.hi.y - extent.lo.y + 1;

	const UnsignedInt cellCount = (extent.hi.x - extent.lo.x + 1) * m_height;
	if (cellCount > m_cellCount)
	{
		delete[] m_cells;
		m_cells = MSGNEW("PathfindMovementMemo") UnsignedInt[cellCount];
		m_cellCount = cellCount;
		m_searchNumber = MAX_SEARCH_NUMBER;
	}

	if (m_searchNumber == MAX_SEARCH_NUMBER)
	{
		// The numbers start over. Forget all answers, so that none of them seems to be a new one.
		memset(m_cells, 0, m_cellCount * sizeof(*m_cells));
		memset(m_units, 0, sizeof(m_units));
		m_searchNumber = 0;
	}
	++m_searchNumber;
}

void PathfindMovementMemo::computeUnitInfo(const Object *obj, ObjectID unitID, UnitInfo &info)
{
	Object *unit = TheGameLogic->findObjectByID(unitID);
	info.unit = unit;
	info.isAlly = false;
	info.isEnemy = false;
	info.isPassableInfantry = false;
	info.canCrush = false;
	info.isBusyAlly = false;
	if (unit == nullptr)
		return;

	// order matters: we want to know if I consider it to be an ally, not vice versa
	const Relationship relationship = obj->getRelationship(unit);
	info.isAlly = relationship == ALLIES;
	info.isEnemy = relationship == ENEMIES;
#ifdef INFANTRY_MOVES_THROUGH_INFANTRY
	info.isPassableInfantry = obj->isKindOf(KINDOF_INFANTRY) && unit->isKindOf(KINDOF_INFANTRY);
#endif
	if (!info.isAlly)
		info.canCrush = obj->canCrushOrSquish(unit, TEST_CRUSH_OR_SQUISH);
#if RTS_GENERALS && RETAIL_COMPATIBLE_PATHFINDING
	else
		info.isBusyAlly = unit->getAIUpdateInterface() != nullptr && !unit->getAIUpdateInterface()->isIdle();
#endif
}

void PathfindMovementMemo::forgetLines()
{
	for (UnsignedInt i = 0; i < m_cellCount; ++i)
		m_cells[i] &= ~static_cast<UnsignedInt>(HAS_LINE | LINE_OPEN);
}

void PathfindMovementMemo::addUnitToLog(ObjectID unitID, const UnitInfo &info)
{
	UnitLogEntry entry;
	entry.unitID = unitID;
	entry.info = info;
	m_unitLog.push_back(entry);
}

const PathfindMovementMemo::UnitInfo &PathfindMovementMemo::getUnitInfo(const Object *obj, ObjectID unitID)
{
	if (!isActive(obj))
	{
		computeUnitInfo(obj, unitID, m_unitInfo);
		if (m_isLogging)
			addUnitToLog(unitID, m_unitInfo);
		return m_unitInfo;
	}

	// Units with the same place replace each other.
	UnitEntry &entry = m_units[static_cast<UnsignedInt>(unitID) % UNIT_COUNT];
	if (entry.unitID != unitID || entry.searchNumber != m_searchNumber)
	{
		computeUnitInfo(obj, unitID, entry.info);
		if (m_isLogging)
			addUnitToLog(unitID, entry.info);
		entry.unitID = unitID;
		entry.searchNumber = m_searchNumber;
	}
	return entry.info;
}
