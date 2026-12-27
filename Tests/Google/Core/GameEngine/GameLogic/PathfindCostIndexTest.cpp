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

#include <gtest/gtest.h>

#include <memory>
#include <random>
#include <vector>

#include "Common/GameDefines.h"
#include "Common/GameType.h"
#include "Lib/ICoord2D.h"
#include "GameLogic/Pathfinder/PathfindCell.h"
#include "GameLogic/Pathfinder/PathfindCellList.h"
#include "GameLogic/Pathfinder/PathfindConstants.h"
#include "GameLogic/Pathfinder/PathfindCostIndex.h"

class PathfindCostIndexTest : public ::testing::TestWithParam<int>
{
protected:
	enum { CELL_COUNT = 3000 };

	void SetUp() override
	{
#if RETAIL_COMPATIBLE_PATHFINDING
		m_previousMode = s_useFixedPathfinding;
		s_useFixedPathfinding = GetParam() != 0;
#endif
		PathfindCellInfo::allocateCellInfos();
	}

	void TearDown() override
	{
		PathfindCellInfo::releaseCellInfos();
#if RETAIL_COMPATIBLE_PATHFINDING
		s_useFixedPathfinding = m_previousMode;
#endif
	}

	// Adds and removes the same cells in a list with the index and in one without it, and compares the order of both.
	void compareOrder(UnsignedInt seed, int costRange)
	{
		std::mt19937 random(seed);
		std::unique_ptr<PathfindCostIndex> index(new PathfindCostIndex);
		std::vector<PathfindCell> indexedCells(CELL_COUNT), walkedCells(CELL_COUNT);
		PathfindCellList indexed(*index, true), walked;
		indexed.reset();

		std::vector<int> open;
		for (int i = 0; i != CELL_COUNT; ++i) {
			const ICoord2D pos = {i, 0};
			ASSERT_TRUE(indexedCells[i].allocateInfo(pos));
			ASSERT_TRUE(walkedCells[i].allocateInfo(pos));
			const UnsignedInt total = random() % costRange;
			const UnsignedInt progress = random() % 8;
			indexedCells[i].setTotalCost(total);
			walkedCells[i].setTotalCost(total);
			indexedCells[i].setCostSoFar(progress);
			walkedCells[i].setCostSoFar(progress);
			indexedCells[i].putOnSortedOpenList(indexed);
			walkedCells[i].putOnSortedOpenList(walked);
			open.push_back(i);

			// A search takes the first cell, or takes out any cell to which it has found a better way.
			if (random() % 3 == 0) {
				size_t which = random() % open.size();
				if (random() % 2) {
					for (which = 0; &walkedCells[open[which]] != walked.getHead(); ++which) {}
				}
				const int cell = open[which];
				open.erase(open.begin() + which);
				indexedCells[cell].removeFromOpenList(indexed);
				walkedCells[cell].removeFromOpenList(walked);
			}

			if (i % 50 == 0 || i + 1 == CELL_COUNT) {
				ASSERT_TRUE(index->isValid()) << "The index was not used, so nothing was compared";
				PathfindCell *a = indexed.getHead();
				PathfindCell *b = walked.getHead();
				size_t count = 0;
				for (; a && b; a = a->getNextOpen(), b = b->getNextOpen(), ++count) {
					ASSERT_EQ(a - &indexedCells[0], b - &walkedCells[0]) << "after cell " << i << " at place " << count;
				}
				ASSERT_EQ(a, nullptr);
				ASSERT_EQ(b, nullptr);
				ASSERT_EQ(count, open.size());
			}
		}

		for (size_t i = 0; i != open.size(); ++i) {
			indexedCells[open[i]].removeFromOpenList(indexed);
			walkedCells[open[i]].removeFromOpenList(walked);
		}
		for (int i = 0; i != CELL_COUNT; ++i) {
			indexedCells[i].releaseInfo();
			walkedCells[i].releaseInfo();
		}
	}

#if RETAIL_COMPATIBLE_PATHFINDING
	Bool m_previousMode;
#endif
};

TEST_P(PathfindCostIndexTest, ManyCellsWithTheSameCostKeepTheOrderOfTheWalk)
{
	for (UnsignedInt seed = 1; seed != 6; ++seed)
		compareOrder(seed, 20);
}

TEST_P(PathfindCostIndexTest, DifferentCostsKeepTheOrderOfTheWalk)
{
	for (UnsignedInt seed = 1; seed != 6; ++seed)
		compareOrder(seed, 0x10000);
}

#if RETAIL_COMPATIBLE_PATHFINDING
INSTANTIATE_TEST_SUITE_P(RetailAndFixed, PathfindCostIndexTest, ::testing::Values(0, 1));
#else
INSTANTIATE_TEST_SUITE_P(Fixed, PathfindCostIndexTest, ::testing::Values(1));
#endif
