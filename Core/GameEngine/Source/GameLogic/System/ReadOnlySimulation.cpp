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

#include "GameLogic/ReadOnlySimulation.h"

#include "WWLib/jobsystem.h"

Int ReadOnlySimulation::s_count = 0;
volatile long ReadOnlySimulation::s_threadCount = 0;

#if defined(_MSC_VER) && _MSC_VER < 1300
static Bool s_isThreadReadOnly = false;
#else
static thread_local Bool s_isThreadReadOnly = false;
#endif

Bool ReadOnlySimulation::isThreadReadOnly()
{
	return s_isThreadReadOnly;
}

ReadOnlySimulationThread::ReadOnlySimulationThread()
{
	DEBUG_ASSERTCRASH(!s_isThreadReadOnly, ("Only one ReadOnlySimulationThread can exist in a thread"));
	s_isThreadReadOnly = true;
	// The headers of VC6 do not accept volatile here.
	::InterlockedIncrement(const_cast<long *>(&ReadOnlySimulation::s_threadCount));
}

ReadOnlySimulationThread::~ReadOnlySimulationThread()
{
	::InterlockedDecrement(const_cast<long *>(&ReadOnlySimulation::s_threadCount));
	s_isThreadReadOnly = false;
}

ReadOnlySimulation::ReadOnlySimulation()
{
	DEBUG_ASSERTCRASH(JobSystemClass::Get_Thread_Index() == 0, ("ReadOnlySimulation must be created in the main thread"));
	++s_count;
}

ReadOnlySimulation::~ReadOnlySimulation()
{
	--s_count;
}
