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

// TheSuperHackers @feature disturbedkh 25/12/2026 Writes checksums of the game simulation to a file after every logic frame.
//
// Two runs of the same replay must produce identical files, no matter how many threads or which optimizations are used.
// If they do not, the first line that differs tells the frame and the part of the simulation that went wrong. Run it again
// with the detail frame set to that frame to get the checksum of every object.
//
// The file has one line per logic frame: frame, object count, and the checksums of the objects, the random number
// generator, the partition manager, the players, the AI, the money of all players and the paths of all units. A line that
// begins with # is information for humans.
//
// The random numbers begin with the same ones each time then, instead of depending on the clock. A save game does not
// contain them, so it would otherwise continue differently after every load.
//
// Network games compare the same data except for the money and the paths. A wrong path would otherwise stay unnoticed until
// the unit gets there.

class SimulationTrace
{
public:
	// These are set by the command line. Without a file name nothing is written.
	static void setFileName(const char *fileName);
	static void setDetailFrame(Int frame);
	static Bool isEnabled();

	// Ends the replay after this many logic frames. 0 plays it to the end.
	static void setFrameCount(Int frameCount);

	// Must be called at the end of a logic frame, before the frame number changes.
	static void onLogicFrameDone();

	// Is true when the requested number of logic frames was written.
	static Bool isFinished();

	static void close();
};
