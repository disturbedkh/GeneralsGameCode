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

class PathfindCellInfo;

// TheSuperHackers @performance disturbedkh 25/12/2026 Finds the place of a cell in the sorted open list without walking
// along the list, which was the most expensive part of long searches.
//
// It remembers the last cell of each total cost. The order of the open list remains exactly the same as with the walk.
// That is only certain if all cells in the list were put there by the current search. The retail compatible pathfinding can
// leave cells marked as open or closed when a search ends early. As soon as a search meets one of these, the index is not
// used until the next search begins, and the list is walked along as before.
class PathfindCostIndex
{
public:
	PathfindCostIndex();

	void reset(Bool useFixedPathfinding); ///< A new search begins.
	void invalidate() { m_isValid = false; } ///< The list is no longer certain to be in order. Walk along it from now on.

	Bool isValid() const { return m_isValid; }
	Bool isUsedWith(Bool useFixedPathfinding) const { return m_isValid && m_useFixedPathfinding == (useFixedPathfinding != 0); }

	UnsignedInt getSearchNumber() const { return m_searchNumber; }
	UnsignedInt getCount() const { return m_count; }

	PathfindCellInfo *findLast(UnsignedInt totalCost) const; ///< The last cell that does not cost more, or null.
	PathfindCellInfo *findLastBelow(UnsignedInt totalCost) const { return totalCost ? findLast(totalCost - 1) : nullptr; }

	void setLast(UnsignedInt totalCost, PathfindCellInfo *info);
	void clearLast(UnsignedInt totalCost);
	PathfindCellInfo *getLast(UnsignedInt totalCost) const { return hasCost(totalCost) ? m_last[totalCost] : nullptr; }

	void addCount() { ++m_count; }
	void removeCount() { --m_count; }

	// The number of cells that are marked as open or closed. If it is not zero when the lists are empty, then marks were left over.
	void addMark() { ++m_markCount; }
	void removeMark() { --m_markCount; }
	Int getMarkCount() const { return m_markCount; }
	void clearMarkCount() { m_markCount = 0; }

private:
	enum
	{
		COST_COUNT = 0x10000, // The total cost is stored in 16 bits.
		WORD_COUNT = COST_COUNT / 32,
		GROUP_COUNT = WORD_COUNT / 32,
		TOP_COUNT = GROUP_COUNT / 32
	};

	Bool hasCost(UnsignedInt totalCost) const { return (m_words[totalCost >> 5] >> (totalCost & 31)) & 1; }

	// Each bit of a level tells whether the word below it has any bits set.
	UnsignedInt m_top[TOP_COUNT];
	UnsignedInt m_groups[GROUP_COUNT];
	UnsignedInt m_words[WORD_COUNT];
	PathfindCellInfo *m_last[COST_COUNT]; // Only valid if the bit of its cost is set.

	UnsignedInt m_searchNumber;
	UnsignedInt m_count;
	Int m_markCount;
	Bool m_isValid;
	Bool m_useFixedPathfinding;
};
