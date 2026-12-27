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

#include "GameLogic/Pathfinder/PathfindCellInfo.h"
#include "GameLogic/Pathfinder/PathfindSearch.h"
#include "WWLib/jobsystem.h"

class LocomotorSet;
class Object;
class Weapon;
class PathfindCell;
class Pathfinder;

/// The route that a unit waits for.
struct PathfindRequest
{
	PathfindRequest() { memset(this, 0, sizeof(*this)); }

	const LocomotorSet *locomotorSet;
	Coord3D destination;
	ObjectID ignoreObstacleID; ///< What the pathfinder ignores.
	ObjectID unitIgnoreObstacleID; ///< What the unit ignores.
	const Weapon *weapon; ///< Look for a place from where the unit can attack with this weapon. Null if it is not about an attack.
	const Object *victim; ///< Null if the unit attacks a place.
	Bool adjustsDestination; ///< Another place close to the destination is better.
	Bool findsClosestOnly; ///< Any place close to the destination will do.
	Bool isLineEnough; ///< No route is searched if the unit can go to the destination in a straight line.
	Real pathCostMultiplier; ///< Of the search for a place close to the destination.
};

// TheSuperHackers @performance disturbedkh 25/12/2026 Searches a route in another thread, on its own copy of the map.
//
// The simulation must not change while it searches, so all searchers have to be finished before the next logic frame begins.
// The copy is made in small tiles when the search gets there. The search does not have to be finished to be useful, because the
// pathfinder can go on from any step of it. The searcher gives up if it meets anything that it cannot reproduce exactly, such
// as a bridge. The pathfinder then searches the route as usual when it is the unit's turn.
class PathfindSearcher
{
public:
	PathfindSearcher();
	~PathfindSearcher();

	Bool start(Pathfinder &master, Object *obj, const PathfindRequest &request); ///< Return false if no thread is available.
	void stop() { m_mustStop = true; } ///< Its result is not needed. The thread ends soon.
	void pause() { m_mustPause = true; } ///< The thread ends soon. What it has found until then remains useful.
	void finish(); ///< Wait for the thread.
	void discard(); ///< Forget the results.

	ObjectID getObjectID() const { return m_objID; }
	Int getCellCount() const; ///< The number of cells of all results.
	Bool gaveUp() const { return m_gaveUp; }

	/// Return null if there is no such result, or if a search on the map of the master would not find the same any more.
	/// The master must be about to begin the main loop of the search that the key describes.
	const PathfindSearchResult *findResult(Pathfinder &master, const Object *obj, const PathfindSearchKey &key, PathfindSearchRejection &rejection);

	// These are for the pathfinder that belongs to this searcher, in the thread that searches.
	void prepareCell(Int x, Int y)
	{
		if (m_tiles[(x >> TILE_SHIFT) * m_tileRows + (y >> TILE_SHIFT)] != m_tileNumber)
			copyTile(x >> TILE_SHIFT, y >> TILE_SHIFT);
	}
	Bool mustStop() const { return m_mustStop; }
	Bool mustPause() const { return m_mustPause; }
	Int getNewCellLimit() const { return m_newCellLimit; } ///< The other cells are left to the master, because it has few infos.
	Bool isGoalReached() const { return m_resultCount > 0 && m_results[m_resultCount - 1].isGoalReached; }
	void giveUp() { m_gaveUp = true; m_mustStop = true; }
	void keepResult(const PathfindSearchKey &key, const PathfindSearchState &state);
	Pathfinder &getMaster() const { return *m_master; }

private:
	PathfindSearcher(const PathfindSearcher &);
	PathfindSearcher &operator=(const PathfindSearcher &);

	enum
	{
		TILE_SHIFT = 4,
		TILE_SIZE = 1 << TILE_SHIFT,
		MAX_RESULTS = 2 ///< The search for a place close to the destination comes after the one for the destination.
	};

	static void run(void *context);
	void search();
	void copyTile(Int tileX, Int tileY);
	void allocateMap();
	void releaseMap();
	Bool isCellCopied(Int x, Int y) const { return m_tiles[(x >> TILE_SHIFT) * m_tileRows + (y >> TILE_SHIFT)] == m_tileNumber; }
	Bool haveUnitsChanged(Pathfinder &master, const Object *obj) const;
	Bool haveCellsChanged(Pathfinder &master, const Object *obj, const PathfindSearchKey &key);

	JobSystemClass::BackgroundTask m_task;
	Pathfinder *m_master;
	Pathfinder *m_pathfinder; ///< Searches on the copy of the map.
	PathfindCellInfoPool m_infoPool;

	Object *m_obj;
	ObjectID m_objID; ///< Invalid if there are no results.
	PathfindRequest m_request;

	PathfindSearchResult m_results[MAX_RESULTS];
	Int m_resultCount;
	volatile Bool m_mustStop;
	volatile Bool m_mustPause;
	Int m_newCellLimit;
	Bool m_gaveUp;

	UnsignedInt m_mapVersion; ///< The version of the map that was searched.
	Int m_checkedCellCount; ///< So many of the cells with changed units do not make a difference.

	UnsignedInt *m_tiles; ///< The number of the search that copied the tile.
	UnsignedInt m_tileNumber;
	Int m_tileColumns;
	Int m_tileRows;
	PathfindCell *m_cells;
	PathfindCell **m_columns;
	ICoord2D m_mapSize;
};

// TheSuperHackers @performance disturbedkh 25/12/2026 Searches the next few routes of the pathfind queue between two logic
// frames, while the game draws. When it is the unit's turn, the pathfinder takes over the result, if it is certain that it
// would find the same. So the simulation does not depend on the number of threads, or on how fast they are.
class PathfindBackground
{
public:
	PathfindBackground();
	~PathfindBackground();

	static Bool isAvailable() { return JobSystemClass::Get_Thread_Count() > 1; }

	Bool start(Pathfinder &master, Object *obj, const PathfindRequest &request);
	void finish(); ///< Wait until no thread searches any more. The results remain.
	void discard(); ///< Also forget the results.

	Bool canStart() const { return m_startedCount < getSearcherCount(); }

	const PathfindSearchResult *findResult(Pathfinder &master, const Object *obj, const PathfindSearchKey &key);

	/// Write to this file how many results were used, and compare each of them with a normal search. Set by the command line.
	static void setCheckFileName(const char *fileName);
	static Bool isChecking() { return s_isChecking; }
	void compare(const PathfindSearchResult &expected, const PathfindSearchResult &found);
	void writeStatistics();
	void onQueueDone(Int cellCount); ///< The unit of time for the statistics.

private:
	PathfindBackground(const PathfindBackground &);
	PathfindBackground &operator=(const PathfindBackground &);

	enum { MAX_SEARCHERS = 6 }; ///< More of them take memory, but hardly find anything that is needed soon.

	static Int getSearcherCount();

	PathfindSearcher *m_searchers[MAX_SEARCHERS];
	Int m_startedCount;

	UnsignedInt m_searchedCount;
	UnsignedInt m_gaveUpCount;
	UnsignedInt m_rejectedCounts[PATHFIND_SEARCH_REJECTION_COUNT];
	UnsignedInt m_differenceCount;
	Real m_usedCells;
	Real m_queueCells;
	UnsignedInt m_queueCount;

	static Bool s_isChecking;
};
