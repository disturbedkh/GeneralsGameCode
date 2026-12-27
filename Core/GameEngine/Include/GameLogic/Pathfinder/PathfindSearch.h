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

#pragma once

#include "GameLogic/Pathfinder/PathfindCell.h"
#include "GameLogic/Pathfinder/PathfindCellList.h"

#include <vector>

/// Everything that the main loop of a search depends on, apart from the map and the units on it. Consists of 32-bit values.
struct PathfindSearchKey
{
	enum Type
	{
		FIND_PATH,
		FIND_CLOSEST_PATH,
		FIND_ATTACK_PATH
	};

	// The searches go on differently after they have come across this many cells.
	enum
	{
		CLOSEST_PATH_CELL_LIMIT = 2000, ///< Only if it knows the way roughly.
		ATTACK_PATH_CELL_LIMIT = 2500
	};

	enum Flags
	{
		IS_HUMAN = 1 << 0,
		IS_CRUSHER = 1 << 1,
		CENTER_IN_CELL = 1 << 2,
		CAN_PATH_THROUGH_UNITS = 1 << 3,
		IS_DOWNHILL_ONLY = 1 << 4,
		IS_TUNNELING = 1 << 5,
		GOT_HIERARCHICAL_PATH = 1 << 6,
		GOAL_ON_OBSTACLE = 1 << 7,
		IS_AIRCRAFT = 1 << 8,
		USES_FIXED_PATHFINDING = 1 << 9,
		CHECKS_LINE_OF_SIGHT = 1 << 10
	};

	PathfindSearchKey() { memset(this, 0, sizeof(*this)); }
	Bool operator==(const PathfindSearchKey &other) const { return memcmp(this, &other, sizeof(*this)) == 0; }

	/// Return 0 if there is no such limit.
	Int getCellLimit() const
	{
		if (type == FIND_ATTACK_PATH)
			return ATTACK_PATH_CELL_LIMIT;
		return type == FIND_CLOSEST_PATH && (flags & GOT_HIERARCHICAL_PATH) != 0 ? CLOSEST_PATH_CELL_LIMIT : 0;
	}

	/// Everything that decides whether a unit can attack from a certain place.
	struct Attack
	{
		/// What the distances and the lines of sight depend on.
		struct Shape
		{
			Coord3D position;
			Int type;
			Real majorRadius;
			Real minorRadius;
			Real circleRadius;
			Real sphereRadius;
			Real height;
			ObjectID slaverID;
			ObjectID containerID;
		};

		const void *weapon; ///< The pointers are only compared.
		const void *currentWeapon;
		const void *weaponTemplate;
		Real range;
		Int distance;
		ObjectID victimID;
		Int victimLayer;
		Coord3D victimPos;
		Shape unit;
		Shape victim;
	};

	UnsignedInt type;
	UnsignedInt flags;
	ObjectID objID;
	ObjectID ignoreObstacleID; ///< What the pathfinder ignores.
	ObjectID unitIgnoreObstacleID; ///< What the unit ignores.
	UnsignedInt surfaces;
	Int radius;
	ICoord2D unitCell;
	ICoord2D startCell;
	ICoord2D goalCell;
	IRegion2D logicalExtent;
	Real pathCostMultiplier;
	Attack attack; ///< Only for an attack path.
};

/// A cell that a search has put into a list. The other cells are given by their place among the cells of the search, plus one.
struct PathfindSearchCell
{
	Bool operator==(const PathfindSearchCell &other) const
	{
		return x == other.x && y == other.y && totalCost == other.totalCost && costSoFar == other.costSoFar
			&& parent == other.parent && nextOpen == other.nextOpen && prevOpen == other.prevOpen && isOpen == other.isOpen
			&& isClosed == other.isClosed && isBlockedByAlly == other.isBlockedByAlly && keepsBlockedByAlly == other.keepsBlockedByAlly
			&& isUnchanged == other.isUnchanged;
	}

	UnsignedShort x;
	UnsignedShort y;
	UnsignedShort totalCost;
	UnsignedShort costSoFar;
	Int parent;
	Int nextOpen;
	Int prevOpen;
	UnsignedInt isOpen : 1;
	UnsignedInt isClosed : 1;
	UnsignedInt isBlockedByAlly : 1;
	UnsignedInt keepsBlockedByAlly : 1; ///< The search has not set this. That is only possible for the start and the goal.
	UnsignedInt isUnchanged : 1; ///< The search has not come across this cell. That is only possible for the goal.
	UnsignedInt hadInfo : 1; ///< Whether the cell had an info before the search came across it.
	UnsignedInt isCounted : 1; ///< The search counts this cell if it did not have an info.
	UnsignedInt unused : 25;
};

/// How far the main loop of a search has got.
struct PathfindSearchState
{
	PathfindSearchState()
		: lastCell(nullptr)
		, closestCell(nullptr)
		, closestDistanceSqr(FLT_MAX)
		, closestDistScreenSqr(FLT_MAX)
		, stepCount(0)
		, cellCount(0)
		, isGoalReached(false)
		, isGoalOccupied(false)
		, isFinished(false)
	{}

	PathfindCell *lastCell; ///< The cell that was examined last.
	PathfindCell *closestCell; ///< The best place that is not the goal, or null.
	Real closestDistanceSqr;
	Real closestDistScreenSqr;
	Int stepCount; ///< The number of cells that were taken from the open list.
	Int cellCount; ///< The number of cells that got an info when they were examined.
	Bool isGoalReached;
	Bool isGoalOccupied; ///< The goal was reached, but another place is needed.
	Bool isFinished; ///< The search ends, even if the open list is not empty.
};

/// The state of a pathfinder during the main loop of a search. The search can go on from here.
struct PathfindSearchResult
{
	PathfindSearchKey key;
	std::vector<PathfindSearchCell> cells; ///< In the order in which the search came across them.
	std::vector<UnsignedByte> passableBlocks; ///< The zone blocks that the search preferred.
	Int openHead;
	Int openTail;
	Int closedHead;
	Int lastCell;
	Int closestCell;
	Real closestDistanceSqr;
	Real closestDistScreenSqr;
	Int stepCount;
	Int cellCount;
	Bool isGoalReached;
	Bool isGoalOccupied;
	Bool isFinished;
	Bool isTunneling;
	Bool isInOrder; ///< The open list is certain to be sorted.
};

/// Notes which cells the main loop of a search comes across, so that its state can be written down.
class PathfindSearchRecord
{
public:
	PathfindSearchRecord() : m_newCellCount(0), m_isActive(false), m_isGoalChanged(false), m_firstOtherNumber(0) { m_isMarkSet[0] = m_isMarkSet[1] = false; }

	Bool isActive() const { return m_isActive; }
	Int getNewCellCount() const { return m_newCellCount; } ///< The number of cells that did not have an info.

	void begin(PathfindCell *goalCell, PathfindCell *startCell);
	void end();

	/// Call this for each cell that the search is about to change.
	void add(PathfindCell *cell, Bool hadInfo, Bool isCounted)
	{
		const Int number = cell->m_info->m_recordNumber;
		if (number == 0)
			addNew(cell, hadInfo, isCounted);
		else if (number < m_firstOtherNumber)
		{
			m_isMarkSet[number - 1] = true;
			if (number == 1)
				m_isGoalChanged = true;
		}
	}

	/// Return false if the state cannot be written down.
	Bool write(const PathfindSearchState &state, const PathfindCostIndex &index, const PathfindCellList &openList, const PathfindCellList &closedList,
		PathfindSearchResult &result) const;

	/// Take the cells out of their lists and release them. Only for a copy of the map.
	void releaseCells();

	/// Whether the result can be restored on this map. The map has to be about to begin the main loop of the same search.
	static Bool canRestore(const PathfindSearchResult &result, PathfindCell *const *map);

	/// Make the cells and lists the same as if this search had got that far on this map.
	void restore(const PathfindSearchResult &result, PathfindCell *const *map, PathfindCostIndex &index,
		PathfindCellList &openList, PathfindCellList &closedList, PathfindSearchState &state);

private:
	void addNew(PathfindCell *cell, Bool hadInfo, Bool isCounted);
	Bool writeNumber(const PathfindCellInfo *info, Int &number) const;
	PathfindCell *getCell(Int number) const { return number != 0 ? m_cells[number - 1] : nullptr; }

	std::vector<PathfindCell *> m_cells;
	std::vector<UnsignedByte> m_cellFlags;
	Int m_newCellCount;
	Bool m_isActive;
	Bool m_isGoalChanged;
	Bool m_isMarkSet[2]; ///< Whether the search has set the mark of the goal and of the start.
	Int m_firstOtherNumber; ///< The first one that is neither the goal nor the start.
};

/// Why the result of a search in the background was not used.
enum PathfindSearchRejection
{
	PATHFIND_SEARCH_USED,
	PATHFIND_SEARCH_MISSING, ///< There is none for this unit.
	PATHFIND_SEARCH_OTHER_KEY, ///< The unit or its destination has changed.
	PATHFIND_SEARCH_OTHER_BLOCKS, ///< Other zone blocks are preferred.
	PATHFIND_SEARCH_MAP_CHANGED,
	PATHFIND_SEARCH_UNITS_CHANGED, ///< A unit has a new relationship to this one, for example.
	PATHFIND_SEARCH_CELLS_CHANGED, ///< Units stand in other places.
	PATHFIND_SEARCH_NO_RESTORE, ///< There are too few cell infos, for example.

	PATHFIND_SEARCH_REJECTION_COUNT
};
