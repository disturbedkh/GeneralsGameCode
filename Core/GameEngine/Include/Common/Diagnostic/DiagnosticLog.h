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

// TheSuperHackers @feature disturbedkh 25/12/2026 Adds a small log file that is also written in Release builds.
//
// DEBUG_LOG and WWDEBUG_SAY are compiled out of Release builds, so display and memory problems of players leave no trace.
// This log records only rare events: the display setup, lost and reset display devices, Direct3D errors, address space use
// and failed memory allocations. It also receives everything that is sent through WWRELEASE_SAY.
//
// The file is DiagnosticLog.txt in the user data folder. The log of the previous launch is kept as DiagnosticLogPrev.txt.
// All functions do nothing while the log is not open.

class DiagnosticLog
{
public:
	// Requires loaded global data, TheVersion and an initialized ClientInstance.
	static void open();
	static void close();

	static void print(const char *format, ...);

	// Prints the address space use whenever it grew by another step. Is cheap enough to be called every frame.
	static void updateAddressSpaceUse();

	// Is safe to call when no memory is left, because it does not allocate any.
	static void onAllocationFailed(size_t numBytes);
};
