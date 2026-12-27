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

// TheSuperHackers @feature disturbedkh 25/12/2026 Marks a stretch of work that asks questions about the simulation, such as
// which enemy is the closest one, but does not change it.
//
// Many of these questions store their answer for the next time they are asked, for example the height of an object above
// the terrain. Several threads must not do that at the same time. It can also change the simulation, because a stored
// height is adjusted when the object moves and then rounds differently than a new one. While a ReadOnlySimulation exists,
// such answers are used if they are there, but they are never stored. This applies to all threads, and it must not depend
// on the number of threads whether it exists, so that all computers of a network game do the same.
//
// Create it in the main thread, around the parallel loop and not inside of it.

class ReadOnlySimulation
{
public:
	ReadOnlySimulation();
	~ReadOnlySimulation();

	static Bool isActive() { return s_count > 0 || (s_threadCount > 0 && isThreadReadOnly()); }

private:
	friend class ReadOnlySimulationThread;

	static Bool isThreadReadOnly();

	ReadOnlySimulation(const ReadOnlySimulation &);
	ReadOnlySimulation &operator=(const ReadOnlySimulation &);

	static Int s_count;
	static volatile long s_threadCount; ///< The number of ReadOnlySimulationThreads.
};

// The same for a single thread, which works in the background while the main thread does something else.
class ReadOnlySimulationThread
{
public:
	ReadOnlySimulationThread();
	~ReadOnlySimulationThread();

private:
	ReadOnlySimulationThread(const ReadOnlySimulationThread &);
	ReadOnlySimulationThread &operator=(const ReadOnlySimulationThread &);
};
