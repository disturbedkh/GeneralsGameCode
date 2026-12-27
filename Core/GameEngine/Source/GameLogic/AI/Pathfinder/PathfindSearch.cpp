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
#include "GameLogic/Pathfinder/PathfindSearch.h"

#include "GameLogic/Pathfinder/PathfindConstants.h"

enum CellFlags
{
	HAD_INFO = 1 << 0,
	IS_COUNTED = 1 << 1
};

void PathfindSearchRecord::begin(PathfindCell *goalCell, PathfindCell *startCell)
{
	m_cells.clear();
	m_cellFlags.clear();
	m_newCellCount = 0;
	m_isActive = true;
	m_isGoalChanged = goalCell == startCell;
	m_isMarkSet[0] = m_isMarkSet[1] = false;
	m_firstOtherNumber = goalCell == startCell ? 2 : 3;

	addNew(goalCell, true, false);
	if (startCell != goalCell)
		addNew(startCell, true, false);
}

void PathfindSearchRecord::end()
{
	for (size_t i = 0; i < m_cells.size(); ++i)
		m_cells[i]->m_info->m_recordNumber = 0;
	m_isActive = false;
}

void PathfindSearchRecord::addNew(PathfindCell *cell, Bool hadInfo, Bool isCounted)
{
	m_cells.push_back(cell);
	m_cellFlags.push_back((hadInfo ? HAD_INFO : 0) | (isCounted ? IS_COUNTED : 0));
	if (!hadInfo)
		++m_newCellCount;
	cell->m_info->m_recordNumber = m_cells.size();
}

Bool PathfindSearchRecord::writeNumber(const PathfindCellInfo *info, Int &number) const
{
	number = info != nullptr ? info->m_recordNumber : 0;
	return info == nullptr || number != 0;
}

Bool PathfindSearchRecord::write(const PathfindSearchState &state, const PathfindCostIndex &index, const PathfindCellList &openList,
	const PathfindCellList &closedList, PathfindSearchResult &result) const
{
	Bool isComplete = writeNumber(openList.getHead() ? openList.getHead()->m_info : nullptr, result.openHead);
	result.openTail = 0;
	result.isInOrder = index.isValid();
#if RETAIL_COMPATIBLE_PATHFINDING
	if (s_useFixedPathfinding) // Otherwise the tail is not used, and can be out of date.
#endif
	{
		isComplete &= writeNumber(openList.getTail() ? openList.getTail()->m_info : nullptr, result.openTail);
	}
	isComplete &= writeNumber(closedList.getHead() ? closedList.getHead()->m_info : nullptr, result.closedHead);
	isComplete &= writeNumber(state.lastCell ? state.lastCell->m_info : nullptr, result.lastCell);
	isComplete &= writeNumber(state.closestCell ? state.closestCell->m_info : nullptr, result.closestCell);
	result.closestDistanceSqr = state.closestDistanceSqr;
	result.closestDistScreenSqr = state.closestDistScreenSqr;
	result.stepCount = state.stepCount;
	result.cellCount = state.cellCount;
	result.isGoalReached = state.isGoalReached;
	result.isGoalOccupied = state.isGoalOccupied;
	result.isFinished = state.isFinished;

	result.cells.resize(m_cells.size());
	for (size_t i = 0; i < m_cells.size(); ++i)
	{
		const PathfindCellInfo &info = *m_cells[i]->m_info;
		PathfindSearchCell &cell = result.cells[i];
		memset(&cell, 0, sizeof(cell));
		cell.x = info.m_pos.x;
		cell.y = info.m_pos.y;
		cell.hadInfo = (m_cellFlags[i] & HAD_INFO) != 0;
		cell.isCounted = (m_cellFlags[i] & IS_COUNTED) != 0;
		if (i == 0 && !m_isGoalChanged)
		{
			cell.isUnchanged = 1;
			isComplete &= !info.m_open && !info.m_closed;
			continue;
		}

		Int parent, nextOpen, prevOpen;
		isComplete &= writeNumber(info.m_pathParent, parent);
		isComplete &= writeNumber(info.m_nextOpen, nextOpen);
		isComplete &= writeNumber(info.m_prevOpen, prevOpen);
		cell.parent = parent;
		cell.nextOpen = nextOpen;
		cell.prevOpen = prevOpen;
		cell.totalCost = info.m_totalCost;
		cell.costSoFar = info.m_costSoFar;
		cell.isOpen = info.m_open;
		cell.isClosed = info.m_closed;
		// The search itself does not look at this, so it can remain what an earlier search has set.
		cell.keepsBlockedByAlly = static_cast<Int>(i) + 1 < m_firstOtherNumber && !m_isMarkSet[i];
		cell.isBlockedByAlly = !cell.keepsBlockedByAlly && m_cells[i]->isBlockedByAlly();
	}
	return isComplete;
}

void PathfindSearchRecord::releaseCells()
{
	for (size_t i = 0; i < m_cells.size(); ++i)
	{
		PathfindCellInfo &info = *m_cells[i]->m_info;
		info.m_nextOpen = nullptr;
		info.m_prevOpen = nullptr;
		info.m_open = FALSE;
		info.m_closed = FALSE;
		info.m_recordNumber = 0;
		m_cells[i]->releaseInfo();
	}
	m_cells.clear();
	m_isActive = false;
}

Bool PathfindSearchRecord::canRestore(const PathfindSearchResult &result, PathfindCell *const *map)
{
	Int newInfoCount = 0;
	Int cellCount = 0; // As this map would count them.
	Bool haveDifferentInfos = false;
	for (size_t i = 0; i < result.cells.size(); ++i)
	{
		const PathfindSearchCell &cell = result.cells[i];
		const PathfindCellInfo *info = map[cell.x][cell.y].m_info;
		if (info == nullptr)
		{
			++newInfoCount;
			cellCount += cell.isCounted;
		}
		else if (info->m_closed || (info->m_open && (result.key.startCell.x != cell.x || result.key.startCell.y != cell.y)))
			return false;

		if ((info != nullptr) != (cell.hadInfo != 0))
			haveDifferentInfos = true;
	}

	if (newInfoCount > PathfindCellInfoPool::getCurrent().getFreeCount())
		return false;

	// The search goes on differently after it has counted a certain number of cells that did not have an info.
	const Int cellLimit = result.key.getCellLimit();
	return !haveDifferentInfos || cellLimit == 0 || std::max(cellCount, result.cellCount) < cellLimit;
}

void PathfindSearchRecord::restore(const PathfindSearchResult &result, PathfindCell *const *map, PathfindCostIndex &index,
	PathfindCellList &openList, PathfindCellList &closedList, PathfindSearchState &state)
{
	const size_t count = result.cells.size();
	m_cells.resize(count);
	size_t i;

	// The cells get their infos in the same order as in the search.
	state.cellCount = 0;
	for (i = 0; i < count; ++i)
	{
		const PathfindSearchCell &source = result.cells[i];
		m_cells[i] = &map[source.x][source.y];
		if (source.isCounted && !m_cells[i]->hasInfo())
			++state.cellCount;
		ICoord2D pos;
		pos.x = source.x;
		pos.y = source.y;
		m_cells[i]->allocateInfo(pos);
	}

	for (i = 0; i < count; ++i)
	{
		const PathfindSearchCell &source = result.cells[i];
		if (source.isUnchanged)
			continue;

		PathfindCell *parent = getCell(source.parent);
		PathfindCell *nextOpen = getCell(source.nextOpen);
		PathfindCell *prevOpen = getCell(source.prevOpen);
		PathfindCellInfo &info = *m_cells[i]->m_info;
		info.m_pathParent = parent ? parent->m_info : nullptr;
		info.m_nextOpen = nextOpen ? nextOpen->m_info : nullptr;
		info.m_prevOpen = prevOpen ? prevOpen->m_info : nullptr;
		info.m_totalCost = source.totalCost;
		info.m_openCost = source.totalCost;
		info.m_costSoFar = source.costSoFar;
		info.m_open = source.isOpen;
		info.m_closed = source.isClosed;
		info.m_searchNumber = 0;
		if (!source.keepsBlockedByAlly)
			m_cells[i]->setBlockedByAlly(source.isBlockedByAlly);
		if (source.isOpen || source.isClosed)
			index.addMark();
	}

	openList.restore(getCell(result.openHead), getCell(result.openTail), result.isInOrder);
	closedList.restore(getCell(result.closedHead), nullptr, result.isInOrder);
	for (i = 0; i < count; ++i)
	{
		if (result.cells[i].isClosed)
			m_cells[i]->m_info->m_searchNumber = index.getSearchNumber();
	}
	state.lastCell = getCell(result.lastCell);
	state.closestCell = getCell(result.closestCell);
	state.closestDistanceSqr = result.closestDistanceSqr;
	state.closestDistScreenSqr = result.closestDistScreenSqr;
	state.stepCount = result.stepCount;
	state.isGoalReached = result.isGoalReached;
	state.isGoalOccupied = result.isGoalOccupied;
	state.isFinished = result.isFinished;
}
