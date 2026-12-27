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
#include "GameLogic/Pathfinder/PathfindMapChanges.h"

UnsignedInt PathfindMapChanges::s_mapVersion = 0;
Bool PathfindMapChanges::s_isListing = false;
Int PathfindMapChanges::s_unitCellCount = 0;
ICoord2D PathfindMapChanges::s_unitCells[MAX_UNIT_CELLS];

void PathfindMapChanges::startListing()
{
	s_unitCellCount = 0;
	s_isListing = true;
}

void PathfindMapChanges::addUnitCell(const ICoord2D &cell)
{
	if (s_unitCellCount == MAX_UNIT_CELLS)
	{
		// The list is not complete from here on, so nothing that was found before can be relied on.
		onMapChanged();
		s_isListing = false;
		return;
	}
	s_unitCells[s_unitCellCount++] = cell;
}
