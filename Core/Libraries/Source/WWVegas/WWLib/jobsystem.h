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

// TheSuperHackers @feature disturbedkh 25/12/2026 Adds a job system that spreads a loop over all processor cores.
//
// Rules that keep the results identical on every computer, which network games and replays depend on:
//
// * The loop is split into chunks by count and chunk size only, never by the number of threads.
// * Chunks run in any order and at the same time. The function must only write to data that belongs to its own indices.
// * To combine results, store one partial result per chunk and combine them in index order after the loop returned.
// * The floating point mode of the caller is used in all threads.
//
// The calling thread works on the loop as well and returns when all chunks are done, so data on its stack can be used.
// A loop that is started from within a chunk, or while another thread runs a loop, simply runs in the thread that started it.
//
// A background task is a single function that runs in another thread, while the thread that started it does something else.
// Loops go first, and a thread that is busy with a task does not delay them, because the others do its share.
//
// Everything runs in the calling thread before Init, after Shutdown, with a single core, and always in VC6 builds.

class JobSystemClass
{
public:
	// Processes the indices begin to end - 1.
	typedef void (*RangeFunc)(void * context, int begin, int end);

	enum { MAX_THREADS = 64 };

	// The thread count includes the calling thread. 0 uses one thread per physical core.
	static void Init(int thread_count = 0);
	static void Shutdown();

	static int Get_Thread_Count();
	static int Get_Physical_Core_Count();

	// Returns 0 to Get_Thread_Count() - 1 within a chunk, to select per thread scratch memory.
	// Results must not depend on it.
	static int Get_Thread_Index();

	// An exception that is thrown by a chunk is thrown again in the calling thread after the other chunks have ended.
	static void Parallel_For(int count, int chunk_size, RangeFunc func, void * context);

	// Takes any object that can be called with (int begin, int end).
	template <class FUNCTOR>
	static void Parallel_For(int count, int chunk_size, FUNCTOR & functor)
	{
		Parallel_For(count, chunk_size, &Call_Functor<FUNCTOR>::Call, &functor);
	}

	typedef void (*BackgroundFunc)(void * context);

	enum { MAX_BACKGROUND_TASKS = 16 };

	// Has to exist, together with everything that its function uses, until it is finished.
	class BackgroundTask
	{
		friend class JobSystemClass;

	public:
		BackgroundTask() : State(FINISHED), Func(0), Context(0), FPMode(0) {}

		// If this is true, then everything that the function wrote can be read.
		bool Is_Finished() const { return State == FINISHED; }

	private:
		BackgroundTask(const BackgroundTask &);
		BackgroundTask & operator=(const BackgroundTask &);

		enum { FINISHED, STARTED };

		volatile long State;
		BackgroundFunc Func;
		void * Context;
		unsigned FPMode;
	};

	// Returns false if no thread can take the task, and then its function is not going to run. The function must not throw.
	// Only the main thread can start and finish tasks. They must be finished before Shutdown.
	static bool Start_Background(BackgroundTask & task, BackgroundFunc func, void * context);

	// Returns when the task is finished. It runs in the calling thread if no other one has begun with it.
	static void Finish_Background(BackgroundTask & task);

	// For the threads of the job system.
	static void Run_Background(BackgroundTask & task);

private:
	template <class FUNCTOR>
	struct Call_Functor
	{
		static void Call(void * context, int begin, int end) { (*static_cast<FUNCTOR *>(context))(begin, end); }
	};
};
