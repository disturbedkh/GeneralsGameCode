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

#include "Common/GameType.h"

#include <vector>

class Object;

// TheSuperHackers @performance disturbedkh 25/12/2026 Remembers what Pathfinder::checkForMovement found out during a search.
//
// A search asks about most cells several times, because it looks along the line to the goal from every cell that it visits.
// The units and the cells do not change while it runs, so the answer remains the same until the search has ended.
class PathfindMovementMemo
{
public:
	/// What a unit in the way means for the searching unit.
	struct UnitInfo
	{
		Object *unit; ///< Null if there is no such unit.
		Bool isAlly;
		Bool isEnemy;
		Bool isPassableInfantry; ///< Both are infantry, which moves through each other.
		Bool canCrush; ///< Only set if it is not an ally.
		Bool isBusyAlly; ///< An ally that does something. Only some versions of the pathfinding ask for this.

		Bool operator==(const UnitInfo &other) const
		{
			return unit == other.unit && isAlly == other.isAlly && isEnemy == other.isEnemy && isPassableInfantry == other.isPassableInfantry
				&& canCrush == other.canCrush && isBusyAlly == other.isBusyAlly;
		}
	};

	struct UnitLogEntry
	{
		ObjectID unitID;
		UnitInfo info;
	};

	struct Answer
	{
		Int allyFixedCount;
		Bool enemyFixed;
		Bool allyMoving;
		Bool allyGoal;
		Bool canMove;

		Bool operator==(const Answer &other) const
		{
			return allyFixedCount == other.allyFixedCount && enemyFixed == other.enemyFixed && allyMoving == other.allyMoving
				&& allyGoal == other.allyGoal && canMove == other.canMove;
		}
	};

	PathfindMovementMemo();
	~PathfindMovementMemo();

	void reset(); ///< Release the memory.

	void begin(const Object *obj, const IRegion2D &extent, Int radius, Bool centerInCell);
	void end() { m_obj = nullptr; }

	Bool isActive(const Object *obj) const { return m_obj != nullptr && m_obj == obj; }
	Bool isActive(const Object *obj, Int radius, Bool centerInCell) const
	{
		return isActive(obj) && m_radius == radius && m_centerInCell == (centerInCell != 0);
	}

	/// The cell is one of the ground layer within the extent that was given to begin.
	Bool find(Int x, Int y, Answer &answer) const;
	Bool store(Int x, Int y, const Answer &answer); ///< Return false if the answer cannot be stored.

	/// Whether the search can go on through this cell on its way along a straight line to the goal.
	/// Unlike the other answers, this one depends on the zone blocks that the search prefers.
	Bool findIsLineOpen(Int x, Int y, Bool &isOpen) const;
	void storeIsLineOpen(Int x, Int y, Bool isOpen);
	void forgetLines();

	/// Whether the unit can end its way here.
	Bool findIsDestination(Int x, Int y, Bool &isDestination) const;
	void storeIsDestination(Int x, Int y, Bool isDestination);

	/// The result is valid until the next call.
	const UnitInfo &getUnitInfo(const Object *obj, ObjectID unitID);

	/// List all units that are asked about, together with the answers.
	void startUnitLog() { m_unitLog.clear(); m_isLogging = true; }
	const std::vector<UnitLogEntry> &getUnitLog() const { return m_unitLog; }

private:
	enum
	{
		// The upper bits of a cell are the number of the search that stored its answer.
		COUNT_BITS = 6,
		ENEMY_FIXED = 1 << COUNT_BITS,
		ALLY_MOVING = 1 << (COUNT_BITS + 1),
		ALLY_GOAL = 1 << (COUNT_BITS + 2),
		CAN_MOVE = 1 << (COUNT_BITS + 3),
		HAS_ANSWER = 1 << (COUNT_BITS + 4),
		LINE_OPEN = 1 << (COUNT_BITS + 5),
		HAS_LINE = 1 << (COUNT_BITS + 6),
		DESTINATION_OK = 1 << (COUNT_BITS + 7),
		HAS_DESTINATION = 1 << (COUNT_BITS + 8),
		OTHER_MASK = LINE_OPEN | HAS_LINE | DESTINATION_OK | HAS_DESTINATION,
		SEARCH_SHIFT = COUNT_BITS + 9,
		MAX_ALLY_COUNT = (1 << COUNT_BITS) - 1,
		MAX_SEARCH_NUMBER = (1 << (32 - SEARCH_SHIFT)) - 1,

		UNIT_COUNT = 256
	};

	struct UnitEntry
	{
		ObjectID unitID;
		UnsignedInt searchNumber;
		UnitInfo info;
	};

	static void computeUnitInfo(const Object *obj, ObjectID unitID, UnitInfo &info);
	void addUnitToLog(ObjectID unitID, const UnitInfo &info);
	void addBits(Int x, Int y, UnsignedInt bits);
	Bool isCurrent(UnsignedInt cell) const { return (cell >> SEARCH_SHIFT) == m_searchNumber; }
	UnsignedInt getIndex(Int x, Int y) const { return (x - m_extent.lo.x) * m_height + (y - m_extent.lo.y); }

	const Object *m_obj;
	Int m_radius;
	Bool m_centerInCell;

	IRegion2D m_extent;
	UnsignedInt m_height;
	UnsignedInt m_cellCount;
	UnsignedInt *m_cells;
	UnsignedInt m_searchNumber;

	UnitEntry m_units[UNIT_COUNT];
	UnitInfo m_unitInfo;

	std::vector<UnitLogEntry> m_unitLog;
	Bool m_isLogging;
};

inline Bool PathfindMovementMemo::find(Int x, Int y, Answer &answer) const
{
	const UnsignedInt cell = m_cells[getIndex(x, y)];
	if (!isCurrent(cell) || !(cell & HAS_ANSWER))
		return false;

	answer.allyFixedCount = cell & MAX_ALLY_COUNT;
	answer.enemyFixed = (cell & ENEMY_FIXED) != 0;
	answer.allyMoving = (cell & ALLY_MOVING) != 0;
	answer.allyGoal = (cell & ALLY_GOAL) != 0;
	answer.canMove = (cell & CAN_MOVE) != 0;
	return true;
}

inline Bool PathfindMovementMemo::store(Int x, Int y, const Answer &answer)
{
	if (answer.allyFixedCount > MAX_ALLY_COUNT)
		return false;

	UnsignedInt &cell = m_cells[getIndex(x, y)];
	const UnsignedInt others = isCurrent(cell) ? (cell & OTHER_MASK) : 0;

	cell = (m_searchNumber << SEARCH_SHIFT)
		| HAS_ANSWER
		| others
		| answer.allyFixedCount
		| (answer.enemyFixed ? ENEMY_FIXED : 0)
		| (answer.allyMoving ? ALLY_MOVING : 0)
		| (answer.allyGoal ? ALLY_GOAL : 0)
		| (answer.canMove ? CAN_MOVE : 0);
	return true;
}

inline void PathfindMovementMemo::addBits(Int x, Int y, UnsignedInt bits)
{
	UnsignedInt &cell = m_cells[getIndex(x, y)];
	if (!isCurrent(cell))
		cell = m_searchNumber << SEARCH_SHIFT;

	cell |= bits;
}

inline Bool PathfindMovementMemo::findIsLineOpen(Int x, Int y, Bool &isOpen) const
{
	const UnsignedInt cell = m_cells[getIndex(x, y)];
	if (!isCurrent(cell) || !(cell & HAS_LINE))
		return false;

	isOpen = (cell & LINE_OPEN) != 0;
	return true;
}

inline void PathfindMovementMemo::storeIsLineOpen(Int x, Int y, Bool isOpen)
{
	addBits(x, y, HAS_LINE | (isOpen ? LINE_OPEN : 0));
}

inline Bool PathfindMovementMemo::findIsDestination(Int x, Int y, Bool &isDestination) const
{
	const UnsignedInt cell = m_cells[getIndex(x, y)];
	if (!isCurrent(cell) || !(cell & HAS_DESTINATION))
		return false;

	isDestination = (cell & DESTINATION_OK) != 0;
	return true;
}

inline void PathfindMovementMemo::storeIsDestination(Int x, Int y, Bool isDestination)
{
	addBits(x, y, HAS_DESTINATION | (isDestination ? DESTINATION_OK : 0));
}

/// Lets a pathfinder remember the answers for as long as this exists. A search within a search of the same unit joins it.
class PathfindMovementMemoScope
{
public:
	PathfindMovementMemoScope(PathfindMovementMemo &memo, const Object *obj, const IRegion2D &extent, Int radius, Bool centerInCell)
		: m_memo(memo)
		, m_isOwner(!memo.isActive(obj, radius, centerInCell))
	{
		if (m_isOwner)
			m_memo.begin(obj, extent, radius, centerInCell);
	}
	~PathfindMovementMemoScope()
	{
		if (m_isOwner)
			m_memo.end();
	}

private:
	PathfindMovementMemoScope(const PathfindMovementMemoScope &);
	PathfindMovementMemoScope &operator=(const PathfindMovementMemoScope &);

	PathfindMovementMemo &m_memo;
	const Bool m_isOwner;
};
