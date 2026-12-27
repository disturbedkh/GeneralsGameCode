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
#include "GameLogic/Pathfinder/PathfindBackground.h"

#include "Common/NameKeyGenerator.h"
#include "GameLogic/AIPathfind.h"
#include "GameLogic/Object.h"
#include "GameLogic/Pathfinder/PathfindMapChanges.h"
#include "GameLogic/ReadOnlySimulation.h"

Bool PathfindBackground::s_isChecking = false;

// The number of infos of the master can become a little smaller until it is the unit's turn.
static const Int INFO_RESERVE = 150;

static FILE *s_checkFile = nullptr;

PathfindSearcher::PathfindSearcher()
	: m_master(nullptr)
	, m_pathfinder(nullptr)
	, m_obj(nullptr)
	, m_objID(INVALID_ID)
	, m_resultCount(0)
	, m_mustStop(false)
	, m_mustPause(false)
	, m_newCellLimit(0)
	, m_gaveUp(false)
	, m_mapVersion(0)
	, m_checkedCellCount(0)
	, m_tiles(nullptr)
	, m_tileNumber(0)
	, m_tileColumns(0)
	, m_tileRows(0)
	, m_cells(nullptr)
	, m_columns(nullptr)
{
	m_mapSize.x = m_mapSize.y = 0;
	m_pathfinder = NEW Pathfinder(*this);
	m_infoPool.allocate();
}

PathfindSearcher::~PathfindSearcher()
{
	stop();
	finish();
	delete m_pathfinder;
	releaseMap();
}

void PathfindSearcher::allocateMap()
{
	const IRegion2D &extent = m_master->m_extent;
	if (m_cells != nullptr && m_mapSize.x == extent.hi.x + 1 && m_mapSize.y == extent.hi.y + 1)
		return;

	releaseMap();
	m_mapSize.x = extent.hi.x + 1;
	m_mapSize.y = extent.hi.y + 1;

	// The cells are not constructed, because each of them is copied before it is used. Windows then only provides memory
	// for the parts of the map that searches get to.
	m_cells = reinterpret_cast<PathfindCell *>(MSGNEW("PathfindSearcher") UnsignedByte[m_mapSize.x * m_mapSize.y * sizeof(PathfindCell)]);
	m_columns = MSGNEW("PathfindSearcher") PathfindCell *[m_mapSize.x];
	for (Int x = 0; x < m_mapSize.x; ++x)
		m_columns[x] = m_cells + x * m_mapSize.y;

	m_tileColumns = ((m_mapSize.x - 1) >> TILE_SHIFT) + 1;
	m_tileRows = ((m_mapSize.y - 1) >> TILE_SHIFT) + 1;
	m_tiles = MSGNEW("PathfindSearcher") UnsignedInt[m_tileColumns * m_tileRows];
	memset(m_tiles, 0, m_tileColumns * m_tileRows * sizeof(*m_tiles));
	m_tileNumber = 0;
}

void PathfindSearcher::releaseMap()
{
	delete[] reinterpret_cast<UnsignedByte *>(m_cells);
	m_cells = nullptr;
	delete[] m_columns;
	m_columns = nullptr;
	delete[] m_tiles;
	m_tiles = nullptr;
}

void PathfindSearcher::copyTile(Int tileX, Int tileY)
{
	const Int endX = std::min<Int>((tileX + 1) << TILE_SHIFT, m_mapSize.x);
	const Int endY = std::min<Int>((tileY + 1) << TILE_SHIFT, m_mapSize.y);
	for (Int x = tileX << TILE_SHIFT; x < endX; ++x)
	{
		for (Int y = tileY << TILE_SHIFT; y < endY; ++y)
		{
			if (!m_columns[x][y].copyForSearch(m_master->m_map[x][y]))
				giveUp();
		}
	}
	m_tiles[tileX * m_tileRows + tileY] = m_tileNumber;
}

Bool PathfindSearcher::start(Pathfinder &master, Object *obj, const PathfindRequest &request)
{
	discard();

	m_master = &master;
	allocateMap();
	m_obj = obj;
	m_objID = obj->getID();
	m_request = request;
	m_mapVersion = PathfindMapChanges::getMapVersion();
	m_checkedCellCount = 0;
	m_mustStop = false;
	m_mustPause = false;
	m_newCellLimit = PathfindCellInfoPool::getCurrent().getFreeCount() - INFO_RESERVE;
	m_gaveUp = false;

	if (++m_tileNumber == 0)
	{
		memset(m_tiles, 0, m_tileColumns * m_tileRows * sizeof(*m_tiles));
		m_tileNumber = 1;
	}

	if (!JobSystemClass::Start_Background(m_task, run, this))
	{
		discard();
		return false;
	}
	return true;
}

void PathfindSearcher::finish()
{
	JobSystemClass::Finish_Background(m_task);
}

void PathfindSearcher::discard()
{
	stop();
	finish();
	m_objID = INVALID_ID;
	m_obj = nullptr;
	m_resultCount = 0;
}

Int PathfindSearcher::getCellCount() const
{
	Int count = 0;
	for (Int i = 0; i < m_resultCount; ++i)
		count += m_results[i].cells.size();
	return count;
}

void PathfindSearcher::run(void *context)
{
	static_cast<PathfindSearcher *>(context)->search();
}

void PathfindSearcher::search()
{
	const ReadOnlySimulationThread readOnly;
	m_infoPool.freeAll();
	PathfindCellInfoPool *const previousPool = PathfindCellInfoPool::setCurrent(&m_infoPool);

	m_pathfinder->beginOnCopy(*m_master, m_columns, m_obj);
	m_pathfinder->searchForRequest(m_obj, m_request);
	m_pathfinder->m_movementMemo.end();

	if (m_infoPool.isBroken())
		giveUp();
	if (m_mustStop)
		m_resultCount = 0;

	PathfindCellInfoPool::setCurrent(previousPool);
}

void PathfindSearcher::keepResult(const PathfindSearchKey &key, const PathfindSearchState &state)
{
	if (m_mustStop)
		return;

	DEBUG_ASSERTCRASH(m_resultCount < MAX_RESULTS, ("Too many searches for a single request"));
	if (m_resultCount == MAX_RESULTS || !m_pathfinder->writeSearch(key, state, m_results[m_resultCount]))
	{
		giveUp();
		return;
	}
	++m_resultCount;
}

Bool PathfindSearcher::haveUnitsChanged(Pathfinder &master, const Object *obj) const
{
	const std::vector<PathfindMovementMemo::UnitLogEntry> &log = m_pathfinder->m_movementMemo.getUnitLog();
	for (size_t i = 0; i < log.size(); ++i)
	{
		if (!(master.m_movementMemo.getUnitInfo(obj, log[i].unitID) == log[i].info))
			return true;
	}
	return false;
}

Bool PathfindSearcher::haveCellsChanged(Pathfinder &master, const Object *obj, const PathfindSearchKey &key)
{
	const IRegion2D &extent = master.m_extent;
	const Bool centerInCell = (key.flags & PathfindSearchKey::CENTER_IN_CELL) != 0;
	const Int cellsAbove = key.radius + (centerInCell ? 1 : 0);

	for (; m_checkedCellCount < PathfindMapChanges::getUnitCellCount(); ++m_checkedCellCount)
	{
		const ICoord2D &changed = PathfindMapChanges::getUnitCell(m_checkedCellCount);
		if (changed.x < 0 || changed.y < 0 || changed.x >= m_mapSize.x || changed.y >= m_mapSize.y)
			continue;

		// The search has not been there, or the units have not really changed.
		if (!isCellCopied(changed.x, changed.y) || m_columns[changed.x][changed.y].hasSameUnits(master.m_map[changed.x][changed.y]))
			continue;

		// The unit covers several cells, so also look at the places from which it reaches this one.
		ICoord2D cell;
		for (cell.x = changed.x - cellsAbove + 1; cell.x <= changed.x + key.radius; ++cell.x)
		{
			for (cell.y = changed.y - cellsAbove + 1; cell.y <= changed.y + key.radius; ++cell.y)
			{
				if (cell.x < extent.lo.x || cell.y < extent.lo.y || cell.x > extent.hi.x || cell.y > extent.hi.y)
					continue;
				if (!master.hasSameAnswers(obj, m_pathfinder->m_movementMemo, cell, key))
					return true;
			}
		}
	}
	return false;
}

const PathfindSearchResult *PathfindSearcher::findResult(Pathfinder &master, const Object *obj, const PathfindSearchKey &key, PathfindSearchRejection &rejection)
{
	DEBUG_ASSERTCRASH(m_task.Is_Finished(), ("The search has to be finished first"));

	rejection = PATHFIND_SEARCH_MISSING;
	const PathfindSearchResult *result = nullptr;
	for (Int i = 0; i < m_resultCount; ++i)
	{
		if (m_results[i].key.type == key.type)
			result = &m_results[i];
	}
	if (result == nullptr)
		return nullptr;

	if (!(result->key == key))
		rejection = PATHFIND_SEARCH_OTHER_KEY;
	else if (m_mapVersion != PathfindMapChanges::getMapVersion())
		rejection = PATHFIND_SEARCH_MAP_CHANGED;
	else if (!master.m_zoneManager.hasSamePassableBlocks(result->passableBlocks))
		rejection = PATHFIND_SEARCH_OTHER_BLOCKS;
	else if (haveUnitsChanged(master, obj))
		rejection = PATHFIND_SEARCH_UNITS_CHANGED;
	else if (haveCellsChanged(master, obj, key))
		rejection = PATHFIND_SEARCH_CELLS_CHANGED;
	else if (!PathfindSearchRecord::canRestore(*result, master.m_map))
		rejection = PATHFIND_SEARCH_NO_RESTORE;
	else
		rejection = PATHFIND_SEARCH_USED;

	return rejection == PATHFIND_SEARCH_USED ? result : nullptr;
}

PathfindBackground::PathfindBackground()
	: m_startedCount(0)
	, m_searchedCount(0)
	, m_gaveUpCount(0)
	, m_differenceCount(0)
	, m_usedCells(0.0f)
	, m_queueCells(0.0f)
	, m_queueCount(0)
{
	memset(m_searchers, 0, sizeof(m_searchers));
	memset(m_rejectedCounts, 0, sizeof(m_rejectedCounts));

	// Object::canCrushOrSquish looks up this name. Make sure that it exists, so that other threads only have to read it.
	TheNameKeyGenerator->nameToKey("SquishCollide");
}

PathfindBackground::~PathfindBackground()
{
	discard();
	for (Int i = 0; i < MAX_SEARCHERS; ++i)
		delete m_searchers[i];
}

Int PathfindBackground::getSearcherCount()
{
	return std::min<Int>(JobSystemClass::Get_Thread_Count() - 1, MAX_SEARCHERS);
}

Bool PathfindBackground::start(Pathfinder &master, Object *obj, const PathfindRequest &request)
{
	if (m_searchers[m_startedCount] == nullptr)
		m_searchers[m_startedCount] = NEW PathfindSearcher;

	if (!m_searchers[m_startedCount]->start(master, obj, request))
		return false;

	++m_startedCount;
	++m_searchedCount;
	return true;
}

void PathfindBackground::finish()
{
	UnsignedInt cellCount = 0;
	for (Int i = 0; i < m_startedCount; ++i)
	{
		// The queue stops after this many cells, so it is not worth it to wait for the routes after that.
		if (cellCount >= PATHFIND_CELLS_PER_FRAME)
			m_searchers[i]->pause();

		m_searchers[i]->finish();
		cellCount += m_searchers[i]->getCellCount();
	}
}

void PathfindBackground::discard()
{
	for (Int i = 0; i < m_startedCount; ++i)
		m_searchers[i]->stop();

	for (Int i = 0; i < m_startedCount; ++i)
	{
		m_gaveUpCount += m_searchers[i]->gaveUp();
		m_searchers[i]->discard();
	}
	m_startedCount = 0;
	PathfindMapChanges::stopListing();
}

void PathfindBackground::onQueueDone(Int cellCount)
{
	m_queueCells += cellCount;
	if (++m_queueCount % 200 == 0)
		writeStatistics();
}

const PathfindSearchResult *PathfindBackground::findResult(Pathfinder &master, const Object *obj, const PathfindSearchKey &key)
{
	PathfindSearchRejection rejection = PATHFIND_SEARCH_MISSING;
	const PathfindSearchResult *result = nullptr;
	for (Int i = 0; i < m_startedCount; ++i)
	{
		if (m_searchers[i]->getObjectID() == key.objID)
		{
			result = m_searchers[i]->findResult(master, obj, key, rejection);
			if (rejection != PATHFIND_SEARCH_MISSING)
				break;
		}
	}

	++m_rejectedCounts[rejection];
	if (result != nullptr)
		m_usedCells += result->cells.size();
	return result;
}

void PathfindBackground::setCheckFileName(const char *fileName)
{
	s_checkFile = fopen(fileName, "w");
	s_isChecking = s_checkFile != nullptr;
}

void PathfindBackground::compare(const PathfindSearchResult &expected, const PathfindSearchResult &found)
{
	const char *difference = nullptr;
	size_t place = 0;
	if (!(expected.key == found.key))
		difference = "key";
	else if (expected.stepCount != found.stepCount)
		difference = "step count";
	else if (expected.isGoalReached != found.isGoalReached || expected.isGoalOccupied != found.isGoalOccupied || expected.isFinished != found.isFinished
		|| expected.isTunneling != found.isTunneling)
		difference = "end";
	else if (expected.closestDistanceSqr != found.closestDistanceSqr || expected.closestDistScreenSqr != found.closestDistScreenSqr)
		difference = "distance";
	else if (expected.openHead != found.openHead || expected.closedHead != found.closedHead)
		difference = "lists";
	else if (expected.lastCell != found.lastCell || expected.closestCell != found.closestCell)
		difference = "last or closest cell";
	else if (expected.passableBlocks != found.passableBlocks)
		difference = "blocks";
	else if (expected.cells.size() != found.cells.size())
		difference = "cell count";
	else
	{
		while (place < found.cells.size() && expected.cells[place] == found.cells[place])
			++place;
		if (place < found.cells.size())
			difference = "cell";
	}

	if (difference == nullptr)
		return;

	++m_differenceCount;
	fprintf(s_checkFile, "DIFFERENT frame %u unit %d type %u: %s at %u, %u and %u cells\n", TheGameLogic->getFrame(), found.key.objID,
		found.key.type, difference, (UnsignedInt)place, (UnsignedInt)expected.cells.size(), (UnsignedInt)found.cells.size());
	fflush(s_checkFile);
}

void PathfindBackground::writeStatistics()
{
	if (s_checkFile == nullptr)
		return;

	fprintf(s_checkFile, "frame %u: %u searched, %u gave up, %u used, %u different. Not used: %u missing, %u other key, %u other blocks, "
		"%u map changed, %u units changed, %u cells changed, %u no restore. Cells: %.0f used of %.0f\n",
		TheGameLogic->getFrame(), m_searchedCount, m_gaveUpCount, m_rejectedCounts[PATHFIND_SEARCH_USED], m_differenceCount,
		m_rejectedCounts[PATHFIND_SEARCH_MISSING], m_rejectedCounts[PATHFIND_SEARCH_OTHER_KEY], m_rejectedCounts[PATHFIND_SEARCH_OTHER_BLOCKS],
		m_rejectedCounts[PATHFIND_SEARCH_MAP_CHANGED], m_rejectedCounts[PATHFIND_SEARCH_UNITS_CHANGED],
		m_rejectedCounts[PATHFIND_SEARCH_CELLS_CHANGED], m_rejectedCounts[PATHFIND_SEARCH_NO_RESTORE], m_usedCells, m_queueCells);
	fflush(s_checkFile);
}
