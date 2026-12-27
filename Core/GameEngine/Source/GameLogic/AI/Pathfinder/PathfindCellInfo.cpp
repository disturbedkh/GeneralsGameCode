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
#include "GameLogic/Pathfinder/PathfindCellInfo.h"

#if RETAIL_COMPATIBLE_PATHFINDING_ALLOCATION
constexpr const UnsignedInt CELL_INFOS_TO_ALLOCATE = 30000;
#else
// TheSuperHackers @tweak Mauller 21/11/2026 Double pathfinding resources to help traversal of large or complex maps.
// Until we embed search info into the maps pathfindCells, this will help pathfinding succeed on larger maps.
constexpr const UnsignedInt CELL_INFOS_TO_ALLOCATE = 60000;
#endif

static PathfindCellInfoPool s_sharedPool;

#if defined(_MSC_VER) && _MSC_VER < 1300
static PathfindCellInfoPool *s_currentPool = nullptr;
#else
static thread_local PathfindCellInfoPool *s_currentPool = nullptr;
#endif

#if RETAIL_COMPATIBLE_PATHFINDING
void PathfindCellInfo::forceCleanPathFindCellInfos()
{
	PathfindCellInfoPool::getCurrent().unlinkAll();
}
#endif

/**
 * Allocates a pool of pathfind cell infos.
 */
void PathfindCellInfo::allocateCellInfos()
{
	s_sharedPool.allocate();
}

/**
 * Releases a pool of pathfind cell infos.
 */
void PathfindCellInfo::releaseCellInfos()
{
	s_sharedPool.release();
}

/**
 * Gets a pathfindcellinfo.
 */
PathfindCellInfo *PathfindCellInfo::getACellInfo(PathfindCell *cell,const ICoord2D &pos)
{
	PathfindCellInfo *info = PathfindCellInfoPool::getCurrent().take();
	if (info) {
		info->m_cell = cell;
		info->m_pos = pos;

		info->m_nextOpen = nullptr;
		info->m_prevOpen = nullptr;
		info->m_pathParent = nullptr;
		info->m_costSoFar = 0;
		info->m_totalCost = 0;
		info->m_open = 0;
		info->m_closed = 0;
		info->m_searchNumber = 0;
		info->m_recordNumber = 0;
		info->m_openCost = 0;
		info->m_obstacleID = INVALID_ID;
		info->m_goalUnitID = INVALID_ID;
		info->m_posUnitID = INVALID_ID;
		info->m_goalAircraftID = INVALID_ID;
		info->m_obstacleIsFence = false;
		info->m_obstacleIsTransparent = false;
		info->m_blockedByAlly = false;
	}
	return info;
}

/**
 * Returns a pathfindcellinfo.
 */
void PathfindCellInfo::releaseACellInfo(PathfindCellInfo *theInfo)
{
	DEBUG_ASSERTCRASH(!theInfo->m_isFree, ("Shouldn't be free."));
	//@ todo -fix this assert on usa04.  jba.
	//DEBUG_ASSERTCRASH(theInfo->m_obstacleID==0, ("Shouldn't be obstacle."));
	PathfindCellInfoPool::getCurrent().give(theInfo);
}

PathfindCellInfoPool::PathfindCellInfoPool()
	: m_infos(nullptr)
	, m_firstFree(nullptr)
	, m_usedCount(0)
	, m_freeCount(0)
	, m_isBroken(false)
{
}

PathfindCellInfoPool::~PathfindCellInfoPool()
{
	delete[] m_infos;
}

void PathfindCellInfoPool::allocate()
{
	release();
	m_infos = MSGNEW("PathfindCellInfo") PathfindCellInfo[CELL_INFOS_TO_ALLOCATE];	// pool[]ify
	freeAll();
}

void PathfindCellInfoPool::release()
{
	if (m_infos == nullptr)
		return; // haven't allocated any yet.

	DEBUG_ASSERTCRASH(m_freeCount == CELL_INFOS_TO_ALLOCATE, ("Error - Allocated cellinfos."));
	delete[] m_infos;
	m_infos = nullptr;
	m_firstFree = nullptr;
	m_usedCount = 0;
	m_freeCount = 0;
}

void PathfindCellInfoPool::freeAll()
{
	m_firstFree = nullptr;
	m_usedCount = 0;
	m_freeCount = CELL_INFOS_TO_ALLOCATE;
	m_isBroken = false;
}

PathfindCellInfo *PathfindCellInfoPool::take()
{
	PathfindCellInfo *info = m_firstFree;
	if (info != nullptr)
	{
		DEBUG_ASSERTCRASH(info->m_isFree, ("Should be freed."));
		m_firstFree = info->m_pathParent;
	}
	else if (m_freeCount > 0)
	{
		info = &m_infos[m_usedCount++];
	}
	else
	{
		m_isBroken = true;
		return nullptr;
	}

	--m_freeCount;
	info->m_isFree = false; // Just allocated it.
	return info;
}

void PathfindCellInfoPool::give(PathfindCellInfo *info)
{
	info->m_pathParent = m_firstFree;
	info->m_isFree = true;
	m_firstFree = info;
	++m_freeCount;
}

void PathfindCellInfoPool::unlinkAll()
{
	// The original loop leaves out the last info of the pool.
	const Int count = std::min<Int>(m_usedCount, CELL_INFOS_TO_ALLOCATE - 1);
	for (Int i = 0; i < count; ++i)
	{
		m_infos[i].m_nextOpen = nullptr;
		m_infos[i].m_prevOpen = nullptr;
		m_infos[i].m_open = FALSE;
		m_infos[i].m_closed = FALSE;
	}
}

PathfindCellInfoPool &PathfindCellInfoPool::getCurrent()
{
	return s_currentPool != nullptr ? *s_currentPool : s_sharedPool;
}

PathfindCellInfoPool *PathfindCellInfoPool::setCurrent(PathfindCellInfoPool *pool)
{
	PathfindCellInfoPool *const previous = s_currentPool;
	s_currentPool = pool;
	return previous;
}

Bool PathfindCellInfoPool::isShared() const
{
	return this == &s_sharedPool;
}
