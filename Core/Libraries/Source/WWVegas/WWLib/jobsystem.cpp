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

#include "jobsystem.h"

#include "WWDebug/wwdebug.h"

#if defined(_WIN32) && !(defined(_MSC_VER) && _MSC_VER < 1300)
#define JOB_SYSTEM_THREADED
#endif

static void Run_Serial(int count, int chunk_size, JobSystemClass::RangeFunc func, void * context)
{
	for (int begin = 0; begin < count; begin += chunk_size)
	{
		func(context, begin, count - begin < chunk_size ? count : begin + chunk_size);
	}
}

#ifdef JOB_SYSTEM_THREADED

#include <atomic>
#include <exception>
#include <float.h>
#include <windows.h>

namespace
{
// Threads look for new work for a few microseconds before they sleep, because waking up a thread takes longer than that.
const int SPIN_COUNT = 500;

// Each thread reserves address space for its stack, which is scarce in a 32-bit process.
const unsigned STACK_RESERVE_SIZE = 256 * 1024;

const unsigned FP_MODE_MASK = _MCW_EM | _MCW_RC | _MCW_DN
#ifdef _M_IX86
	| _MCW_PC
#endif
	;

// Describes the current loop. It is only written while no chunk of any loop can be claimed.
// The members are atomic, because a late thread may read them meanwhile. It then fails to claim a chunk and reads them again.
struct LoopStruct
{
	std::atomic<JobSystemClass::RangeFunc> Func;
	std::atomic<void *> Context;
	std::atomic<int> Count;
	std::atomic<int> ChunkSize;
	std::atomic<int> ChunkCount;
	std::atomic<unsigned> FPMode;
};

LoopStruct _Loop;

// The upper half is the number of the loop and the lower half is its next unclaimed chunk. Claiming both at once
// guarantees that a thread never works on a chunk with the description of another loop.
std::atomic<unsigned long long> _Claim;
std::atomic<int> _UnfinishedChunks;
std::atomic<int> _SleepingThreads;
std::atomic<bool> _CallerSleeps;
std::atomic<bool> _Quit;
std::atomic<bool> _LoopActive;

std::atomic<bool> _HasException;
std::exception_ptr _Exception;

// Tasks that no thread has begun with yet. Whoever takes a task out of here runs it.
std::atomic<JobSystemClass::BackgroundTask *> _WaitingTasks[JobSystemClass::MAX_BACKGROUND_TASKS];
std::atomic<int> _WaitingTaskCount;
std::atomic<bool> _TaskCallerSleeps;

HANDLE _TaskEvent;
HANDLE _WakeSemaphore;
HANDLE _DoneEvent;
HANDLE _Threads[JobSystemClass::MAX_THREADS];
int _ThreadCount = 1;

thread_local int _ThreadIndex = 0;
thread_local bool _InChunk = false;

bool Has_Unclaimed_Chunk()
{
	const unsigned long long claim = _Claim.load();
	return static_cast<int>(claim & 0xFFFFFFFF) < _Loop.ChunkCount.load();
}

bool Has_Work()
{
	return Has_Unclaimed_Chunk() || _WaitingTaskCount.load() > 0;
}

void Set_FP_Mode(unsigned mode)
{
	if ((_controlfp(0, 0) & FP_MODE_MASK) != (mode & FP_MODE_MASK))
		_controlfp(mode, FP_MODE_MASK);
}

void Run_Chunk(JobSystemClass::RangeFunc func, void * context, int begin, int end)
{
	// Chunks still have to be counted after an exception, but there is no point in running them.
	if (_HasException.load())
		return;

	_InChunk = true;
	try
	{
		func(context, begin, end);
	}
	catch (...)
	{
		if (!_HasException.exchange(true))
			_Exception = std::current_exception();
	}
	_InChunk = false;
}

// Works on the current loop until all of its chunks are claimed.
void Run_Chunks()
{
	for (;;)
	{
		unsigned long long claim = _Claim.load();
		const int chunk = static_cast<int>(claim & 0xFFFFFFFF);

		const JobSystemClass::RangeFunc func = _Loop.Func.load();
		void * const context = _Loop.Context.load();
		const int count = _Loop.Count.load();
		const int chunk_size = _Loop.ChunkSize.load();
		const int chunk_count = _Loop.ChunkCount.load();
		const unsigned fp_mode = _Loop.FPMode.load();

		if (chunk >= chunk_count)
		{
			// The description may belong to another loop than the claim. Only trust it if the claim did not change.
			if (_Claim.load() == claim)
				return;
			continue;
		}

		if (!_Claim.compare_exchange_strong(claim, claim + 1))
			continue;

		Set_FP_Mode(fp_mode);

		const int begin = chunk * chunk_size;
		Run_Chunk(func, context, begin, count - begin < chunk_size ? count : begin + chunk_size);

		if (_UnfinishedChunks.fetch_sub(1) == 1 && _CallerSleeps.load())
			::SetEvent(_DoneEvent);
	}
}

// Returns false if the thread is no longer registered as sleeping, because it is about to be woken up.
bool Take_Sleeping_Thread()
{
	int sleeping = _SleepingThreads.load();
	while (sleeping > 0)
	{
		if (_SleepingThreads.compare_exchange_weak(sleeping, sleeping - 1))
			return true;
	}
	return false;
}

void Wait_For_Work()
{
	for (int spin = 0; spin < SPIN_COUNT; ++spin)
	{
		if (_Quit.load() || Has_Work())
			return;
		YieldProcessor();
	}

	// Register before looking for work once more. Otherwise work that starts in between would not wake up this thread.
	_SleepingThreads.fetch_add(1);

	if ((_Quit.load() || Has_Work()) && Take_Sleeping_Thread())
		return;

	::WaitForSingleObject(_WakeSemaphore, INFINITE);
}

// Takes a task that no thread has begun with yet, or null if there is none. If a task is given, only takes that one.
JobSystemClass::BackgroundTask * Take_Waiting_Task(JobSystemClass::BackgroundTask * wanted)
{
	for (int i = 0; i < JobSystemClass::MAX_BACKGROUND_TASKS && _WaitingTaskCount.load() > 0; ++i)
	{
		JobSystemClass::BackgroundTask * task = _WaitingTasks[i].load();
		if (task != nullptr && (wanted == nullptr || task == wanted) && _WaitingTasks[i].compare_exchange_strong(task, nullptr))
		{
			_WaitingTaskCount.fetch_sub(1);
			return task;
		}
	}
	return nullptr;
}

DWORD WINAPI Thread_Function(void * parameter)
{
	_ThreadIndex = static_cast<int>(reinterpret_cast<INT_PTR>(parameter));

	while (!_Quit.load())
	{
		Run_Chunks();
		if (JobSystemClass::BackgroundTask * const task = Take_Waiting_Task(nullptr))
			JobSystemClass::Run_Background(*task);
		else
			Wait_For_Work();
	}
	return 0;
}

} // namespace

int JobSystemClass::Get_Physical_Core_Count()
{
	int core_count = 0;
	DWORD size = 0;
	::GetLogicalProcessorInformation(nullptr, &size);

	if (::GetLastError() == ERROR_INSUFFICIENT_BUFFER)
	{
		const int info_count = static_cast<int>(size / sizeof(SYSTEM_LOGICAL_PROCESSOR_INFORMATION)) + 1;
		SYSTEM_LOGICAL_PROCESSOR_INFORMATION * infos = new SYSTEM_LOGICAL_PROCESSOR_INFORMATION[info_count];
		size = info_count * sizeof(SYSTEM_LOGICAL_PROCESSOR_INFORMATION);

		DWORD_PTR process_mask = 0;
		DWORD_PTR system_mask = 0;
		::GetProcessAffinityMask(::GetCurrentProcess(), &process_mask, &system_mask);

		if (::GetLogicalProcessorInformation(infos, &size))
		{
			for (int i = 0; i < static_cast<int>(size / sizeof(SYSTEM_LOGICAL_PROCESSOR_INFORMATION)); ++i)
			{
				// Only count cores that this process is allowed to use.
				if (infos[i].Relationship == RelationProcessorCore && (process_mask == 0 || (infos[i].ProcessorMask & process_mask) != 0))
					++core_count;
			}
		}
		delete[] infos;
	}

	if (core_count == 0)
	{
		SYSTEM_INFO info;
		::GetSystemInfo(&info);
		core_count = static_cast<int>(info.dwNumberOfProcessors);
	}
	return core_count;
}

void JobSystemClass::Init(int thread_count)
{
	WWASSERT(_ThreadCount == 1);
	if (_ThreadCount != 1)
		return;

	if (thread_count <= 0)
		thread_count = Get_Physical_Core_Count();
	if (thread_count > MAX_THREADS)
		thread_count = MAX_THREADS;
	if (thread_count <= 1)
		return;

	_Quit = false;
	_WakeSemaphore = ::CreateSemaphore(nullptr, 0, MAX_THREADS, nullptr);
	_DoneEvent = ::CreateEvent(nullptr, FALSE, FALSE, nullptr);
	_TaskEvent = ::CreateEvent(nullptr, FALSE, FALSE, nullptr);

	// Continue with fewer threads if one cannot be created.
	while (_ThreadCount < thread_count)
	{
		const HANDLE thread = ::CreateThread(nullptr, STACK_RESERVE_SIZE, Thread_Function,
			reinterpret_cast<void *>(static_cast<INT_PTR>(_ThreadCount)), STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
		if (thread == nullptr)
			break;
		_Threads[_ThreadCount++] = thread;
	}
}

void JobSystemClass::Shutdown()
{
	if (_WakeSemaphore == nullptr)
		return;

	WWASSERT(_WaitingTaskCount.load() == 0);

	_Quit = true;
	while (Take_Sleeping_Thread())
		::ReleaseSemaphore(_WakeSemaphore, 1, nullptr);

	for (int i = 1; i < _ThreadCount; ++i)
	{
		::WaitForSingleObject(_Threads[i], INFINITE);
		::CloseHandle(_Threads[i]);
	}

	::CloseHandle(_WakeSemaphore);
	::CloseHandle(_DoneEvent);
	::CloseHandle(_TaskEvent);
	_WakeSemaphore = nullptr;
	_DoneEvent = nullptr;
	_TaskEvent = nullptr;
	_ThreadCount = 1;
}

int JobSystemClass::Get_Thread_Count()
{
	return _ThreadCount;
}

int JobSystemClass::Get_Thread_Index()
{
	return _ThreadIndex;
}

void JobSystemClass::Parallel_For(int count, int chunk_size, RangeFunc func, void * context)
{
	WWASSERT(chunk_size > 0);
	if (count <= 0)
		return;
	if (chunk_size <= 0)
		chunk_size = 1;

	const int chunk_count = (count - 1) / chunk_size + 1;

	if (chunk_count == 1 || _ThreadCount == 1 || _InChunk || _LoopActive.exchange(true))
	{
		Run_Serial(count, chunk_size, func, context);
		return;
	}

	_Loop.Func = func;
	_Loop.Context = context;
	_Loop.Count = count;
	_Loop.ChunkSize = chunk_size;
	_Loop.FPMode = _controlfp(0, 0);
	_UnfinishedChunks = chunk_count;

	// All chunks of the previous loop are claimed, so nothing can be claimed until the claim is replaced. The chunk count
	// is therefore written last but one, and the claim, which carries the number of the new loop, is written last.
	const unsigned long long loop_number = (_Claim.load() >> 32) + 1;
	_Claim = (loop_number << 32) | 0x7FFFFFFF;
	_Loop.ChunkCount = chunk_count;
	_Claim = ((loop_number + 1) << 32);

	int wake_count = 0;
	while (wake_count < chunk_count - 1 && Take_Sleeping_Thread())
		++wake_count;
	if (wake_count > 0)
		::ReleaseSemaphore(_WakeSemaphore, wake_count, nullptr);

	Run_Chunks();

	for (int spin = 0; spin < SPIN_COUNT && _UnfinishedChunks.load() != 0; ++spin)
		YieldProcessor();

	if (_UnfinishedChunks.load() != 0)
	{
		_CallerSleeps = true;
		while (_UnfinishedChunks.load() != 0)
			::WaitForSingleObject(_DoneEvent, INFINITE);
		_CallerSleeps = false;
	}

	std::exception_ptr exception;
	if (_HasException.load())
	{
		exception = _Exception;
		_Exception = nullptr;
		_HasException = false;
	}

	_LoopActive = false;

	if (exception != nullptr)
		std::rethrow_exception(exception);
}

void JobSystemClass::Run_Background(BackgroundTask & task)
{
	Set_FP_Mode(task.FPMode);

	// Loops within a task run in the same thread, the same as within a chunk.
	const bool was_in_chunk = _InChunk;
	_InChunk = true;
	task.Func(task.Context);
	_InChunk = was_in_chunk;

	// The task may no longer exist after this.
	::InterlockedExchange(&task.State, BackgroundTask::FINISHED);

	if (_TaskCallerSleeps.load())
		::SetEvent(_TaskEvent);
}

bool JobSystemClass::Start_Background(BackgroundTask & task, BackgroundFunc func, void * context)
{
	WWASSERT(task.Is_Finished());
	if (_ThreadCount == 1 || _InChunk)
		return false;

	for (int i = 0; i < MAX_BACKGROUND_TASKS; ++i)
	{
		if (_WaitingTasks[i].load() != nullptr)
			continue;

		task.Func = func;
		task.Context = context;
		task.FPMode = _controlfp(0, 0);
		::InterlockedExchange(&task.State, BackgroundTask::STARTED);

		// Count the task first, because a thread can take it as soon as it is visible.
		_WaitingTaskCount.fetch_add(1);
		_WaitingTasks[i] = &task;

		if (Take_Sleeping_Thread())
			::ReleaseSemaphore(_WakeSemaphore, 1, nullptr);
		return true;
	}
	return false;
}

void JobSystemClass::Finish_Background(BackgroundTask & task)
{
	if (task.Is_Finished())
		return;

	if (Take_Waiting_Task(&task) != nullptr)
	{
		Run_Background(task);
		return;
	}

	for (int spin = 0; spin < SPIN_COUNT && !task.Is_Finished(); ++spin)
		YieldProcessor();

	if (!task.Is_Finished())
	{
		_TaskCallerSleeps = true;
		while (!task.Is_Finished())
			::WaitForSingleObject(_TaskEvent, INFINITE);
		_TaskCallerSleeps = false;
	}
}

#else // JOB_SYSTEM_THREADED

void JobSystemClass::Init(int)
{
}

void JobSystemClass::Shutdown()
{
}

int JobSystemClass::Get_Thread_Count()
{
	return 1;
}

int JobSystemClass::Get_Physical_Core_Count()
{
	return 1;
}

int JobSystemClass::Get_Thread_Index()
{
	return 0;
}

void JobSystemClass::Parallel_For(int count, int chunk_size, RangeFunc func, void * context)
{
	if (chunk_size <= 0)
		chunk_size = 1;
	Run_Serial(count, chunk_size, func, context);
}

bool JobSystemClass::Start_Background(BackgroundTask &, BackgroundFunc, void *)
{
	return false;
}

void JobSystemClass::Finish_Background(BackgroundTask &)
{
}

#endif // JOB_SYSTEM_THREADED
