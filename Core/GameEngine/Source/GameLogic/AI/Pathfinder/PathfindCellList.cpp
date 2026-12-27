/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2025 Electronic Arts Inc.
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
#include "GameLogic/Pathfinder/PathfindCell.h"
#include "GameLogic/Pathfinder/PathfindCellList.h"
#include "GameLogic/Pathfinder/PathfindConstants.h"

static PathfindCostIndex &getUnusedIndex()
{
	static PathfindCostIndex index; // Never valid, because no list resets it.
	return index;
}

PathfindCellList::PathfindCellList() : m_head(nullptr), m_tail(nullptr), m_index(getUnusedIndex()), m_isOpenList(false)
{
}

Bool PathfindCellList::canReverseSort(PathfindCell& currentCell) const
{
	if (m_head && m_tail)
		return m_head->getTotalCostDifference(currentCell) > m_tail->getTotalCostDifference(currentCell);

	return false;
}

void PathfindCellList::restore(PathfindCell* head, PathfindCell* tail, Bool isInOrder)
{
	m_head = nullptr;
	m_tail = nullptr;
	if (m_isOpenList)
		resetIndex();

	m_head = head;
	m_tail = tail;
	if (!m_isOpenList)
		return;

	if (!isInOrder)
	{
		m_index.invalidate();
		return;
	}
	for (PathfindCell *cell = head; cell; cell = cell->getNextOpen())
		cell->addToIndex(*this);
}

void PathfindCellList::resetIndex()
{
#if RETAIL_COMPATIBLE_PATHFINDING
	m_index.reset(s_useFixedPathfinding);
#else
	m_index.reset(true);
#endif

	// The retail compatible pathfinding makes the start cell the head of the list without adding it.
	if (m_head)
	{
		m_index.addMark();
		m_head->addToIndex(*this);
	}
}
