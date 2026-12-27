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

#pragma once

#include "PathfindCostIndex.h"

class PathfindCell;

// TheSuperHackers @info The PathfindCellList class acts as a new management class for the pathfindcell open and closed lists
class PathfindCellList
{
	friend class PathfindCell;

public:
	PathfindCellList(); ///< A list without an index. It is walked along to find the place of a cell.

	// The open and the closed list of a pathfinder share the index, but only the open list is sorted with it.
	PathfindCellList(PathfindCostIndex &index, Bool isOpenList) : m_head(nullptr), m_tail(nullptr), m_index(index), m_isOpenList(isOpenList) {}

#if RETAIL_COMPATIBLE_PATHFINDING
	void reset(PathfindCell* newHead = nullptr) { m_head = newHead; m_tail = nullptr; if (m_isOpenList) resetIndex(); }
#else
	void reset() { m_head = nullptr; m_tail = nullptr; if (m_isOpenList) resetIndex(); }
#endif

	void restore(PathfindCell* head, PathfindCell* tail, Bool isInOrder); ///< Take over a list that was linked elsewhere.

	PathfindCell* getHead() const { return m_head; }
	PathfindCell* getTail() const { return m_tail; }

	Bool empty() const { return m_head == nullptr; }

	Bool canReverseSort(PathfindCell& currentCell) const;

private:
	void resetIndex();

	PathfindCell* m_head;
	PathfindCell* m_tail;
	PathfindCostIndex& m_index;
	const Bool m_isOpenList;
};
