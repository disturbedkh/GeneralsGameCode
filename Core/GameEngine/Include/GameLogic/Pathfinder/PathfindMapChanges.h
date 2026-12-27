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

// TheSuperHackers @performance disturbedkh 25/12/2026 Keeps track of what changes on the pathfind map while there are routes
// that were searched in the background, so that a route is only used if a search would still find the same.
//
// Everything that rarely changes, such as obstacles, zones, bridges and the terrain, has a single version number. The units
// move all the time, so the cells of the ground that they enter and leave are listed.
class PathfindMapChanges
{
public:
	static void onMapChanged() { ++s_mapVersion; }
	static void onUnitsChanged(const ICoord2D &cell) { if (s_isListing) addUnitCell(cell); }

	static UnsignedInt getMapVersion() { return s_mapVersion; }

	static void startListing(); ///< Forget the listed cells and begin again.
	static void stopListing() { s_isListing = false; }

	static Int getUnitCellCount() { return s_unitCellCount; }
	static const ICoord2D &getUnitCell(Int index) { return s_unitCells[index]; }

private:
	enum { MAX_UNIT_CELLS = 8192 };

	static void addUnitCell(const ICoord2D &cell);

	static UnsignedInt s_mapVersion;
	static Bool s_isListing;
	static Int s_unitCellCount;
	static ICoord2D s_unitCells[MAX_UNIT_CELLS];
};
