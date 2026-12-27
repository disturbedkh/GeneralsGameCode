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

// TheSuperHackers @feature disturbedkh 25/12/2026 Finds the code that writes to shared memory while something runs that is
// supposed to only read, for example the body of a parallel loop.
//
// It makes the variables and the heap of the game read-only. Every write then raises an exception, which is recorded with
// the place in the code that caused it, and the write is let through. This is exact, but slow. It only works for the
// thread that started it, so run the work in that thread alone.

class WriteDetector
{
public:
	enum { MAX_WRITERS = 128, MAX_CALLERS = 12 };

	struct Writer
	{
		UnsignedInt count;
		UnsignedInt address;               ///< memory that was written first
		UnsignedInt code[MAX_CALLERS];     ///< offsets in the program: the writing code, and what looks like its callers
	};

	// Returns false if the platform does not support it.
	static Bool start();
	static void stop();

	// These are valid until the next start.
	static Int getWriterCount();
	static const Writer &getWriter(Int index);
};
