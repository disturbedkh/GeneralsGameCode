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

class Object;
class SimpleObjectIterator;

// TheSuperHackers @feature disturbedkh 25/12/2026 Proves that searches for objects can run in several threads at once.
//
// Every search of the game is done twice, at first as part of a ReadOnlySimulation and then normally. Both must find the
// same. After some of the logic frames, all units also look for targets, at first one after the other and then in all
// threads at once. Both must find the same as well. Now and then WriteDetector lists what a search writes to.
//
// None of this changes the simulation, so a SimulationTrace must be identical with and without this check.

class SearchCheck
{
public:
	// This is set by the command line. Without a file name nothing is checked.
	static void setFileName(const char *fileName);

	static Bool isEnabled() { return s_isEnabled; }

	// Must be called at the end of a logic frame, before the frame number changes.
	static void onLogicFrameDone();

	// Must enclose the first of the two searches.
	static void beginReadOnlySearch();
	static void endReadOnlySearch();

	// Must be called after the second one.
	static void compareSearch(Object *expected, Real expectedDist, SimpleObjectIterator *expectedIter,
		Object *found, Real foundDist, SimpleObjectIterator *foundIter);

private:
	static Bool s_isEnabled;
};
