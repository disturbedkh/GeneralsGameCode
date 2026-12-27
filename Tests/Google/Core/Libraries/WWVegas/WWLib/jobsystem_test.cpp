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

#include <gtest/gtest.h>
#include <atomic>
#include <chrono>
#include <float.h>
#include <stdexcept>
#include <thread>
#include <vector>

#include "WWLib/jobsystem.h"

namespace
{
// Starts the job system for one scope, so that a failed test does not affect the next one.
struct JobSystemScope
{
	explicit JobSystemScope(int threadCount) { JobSystemClass::Init(threadCount); }
	~JobSystemScope() { JobSystemClass::Shutdown(); }
};

const int ThreadCounts[] = { 1, 2, 3, 4, 7, 12, 24, 64 };

struct CountVisits
{
	std::vector<std::atomic<int>> visits;
	explicit CountVisits(int count) : visits(count) {}
	void operator()(int begin, int end)
	{
		for (int i = begin; i < end; ++i)
			++visits[i];
	}
};

// Sums floats of very different size, whose result depends on the order and grouping of the additions.
struct SumChunks
{
	const std::vector<float> &values;
	std::vector<float> sums;
	int chunkSize;

	SumChunks(const std::vector<float> &v, int size) : values(v), sums((v.size() + size - 1) / size), chunkSize(size) {}
	void operator()(int begin, int end)
	{
		float sum = 0.0f;
		for (int i = begin; i < end; ++i)
			sum += values[i];
		sums[begin / chunkSize] = sum;
	}
	float combine() const
	{
		float sum = 0.0f;
		for (float value : sums)
			sum += value;
		return sum;
	}
};
} // namespace

TEST(JobSystem, VisitsEveryIndexExactlyOnce)
{
	for (int threadCount : ThreadCounts)
	{
		JobSystemScope scope(threadCount);
		EXPECT_EQ(JobSystemClass::Get_Thread_Count(), threadCount);

		for (int count : { 0, 1, 2, 63, 64, 65, 1000, 10007 })
		{
			for (int chunkSize : { 1, 7, 64, 20000 })
			{
				CountVisits visit(count);
				JobSystemClass::Parallel_For(count, chunkSize, visit);
				for (int i = 0; i < count; ++i)
					ASSERT_EQ(visit.visits[i].load(), 1) << "index " << i << " of " << count << ", chunk size " << chunkSize << ", threads " << threadCount;
			}
		}
	}
}

TEST(JobSystem, ResultDoesNotDependOnThreadCount)
{
	std::vector<float> values(100003);
	unsigned seed = 12345;
	for (float &value : values)
	{
		seed = seed * 1664525u + 1013904223u;
		value = static_cast<float>(static_cast<int>(seed)) * ((seed & 0x700) ? 1e-6f : 1e3f);
	}

	SumChunks expected(values, 256);
	JobSystemClass::Parallel_For(static_cast<int>(values.size()), 256, expected);

	for (int threadCount : ThreadCounts)
	{
		JobSystemScope scope(threadCount);
		for (int repeat = 0; repeat < 50; ++repeat)
		{
			SumChunks actual(values, 256);
			JobSystemClass::Parallel_For(static_cast<int>(values.size()), 256, actual);
			ASSERT_EQ(actual.combine(), expected.combine()) << "threads " << threadCount;
		}
	}
}

// Many tiny loops directly after each other are most likely to expose a thread that works on the wrong loop.
TEST(JobSystem, SurvivesManyShortLoops)
{
	for (int threadCount : { 2, 12, 24 })
	{
		JobSystemScope scope(threadCount);
		for (int loop = 0; loop < 40000; ++loop)
		{
			const int count = 1 + loop % 37;
			int results[37] = {};
			auto fill = [&results, loop](int begin, int end) { for (int i = begin; i < end; ++i) results[i] += loop + i; };
			JobSystemClass::Parallel_For(count, 1 + loop % 3, fill);
			for (int i = 0; i < 37; ++i)
				ASSERT_EQ(results[i], i < count ? loop + i : 0) << "loop " << loop << ", threads " << threadCount;
		}
	}
}

TEST(JobSystem, SplitsLoopsTheSameWayForAnyThreadCount)
{
	for (int threadCount : ThreadCounts)
	{
		JobSystemScope scope(threadCount);
		std::vector<int> ends(11);
		auto record = [&ends](int begin, int end) { ends[begin / 100] = end; };
		JobSystemClass::Parallel_For(1050, 100, record);
		for (int chunk = 0; chunk < 11; ++chunk)
			EXPECT_EQ(ends[chunk], chunk == 10 ? 1050 : (chunk + 1) * 100);
	}
}

TEST(JobSystem, NestedLoopsRunInTheSameThread)
{
	JobSystemScope scope(8);
	std::atomic<int> total(0);
	std::atomic<int> wrongThread(0);
	auto outer = [&](int begin, int end)
	{
		const int index = JobSystemClass::Get_Thread_Index();
		auto inner = [&](int innerBegin, int innerEnd)
		{
			total += innerEnd - innerBegin;
			if (JobSystemClass::Get_Thread_Index() != index)
				++wrongThread;
		};
		for (int i = begin; i < end; ++i)
			JobSystemClass::Parallel_For(100, 9, inner);
	};
	JobSystemClass::Parallel_For(200, 1, outer);
	EXPECT_EQ(total.load(), 200 * 100);
	EXPECT_EQ(wrongThread.load(), 0);
}

TEST(JobSystem, ThrowsExceptionsInTheCallingThread)
{
	for (int threadCount : { 1, 8 })
	{
		JobSystemScope scope(threadCount);
		auto fail = [](int begin, int) { if (begin == 500) throw std::runtime_error("chunk 500"); };
		EXPECT_THROW(JobSystemClass::Parallel_For(1000, 1, fail), std::runtime_error);

		// The job system must still work afterwards.
		CountVisits visit(1000);
		JobSystemClass::Parallel_For(1000, 1, visit);
		for (int i = 0; i < 1000; ++i)
			ASSERT_EQ(visit.visits[i].load(), 1);
	}
}

// The simulation changes the floating point mode. Other threads start with the default one.
TEST(JobSystem, UsesTheFloatingPointModeOfTheCaller)
{
	JobSystemScope scope(12);
	const unsigned original = _controlfp(0, 0);
	for (unsigned rounding : { _RC_CHOP, _RC_NEAR, _RC_UP })
	{
		_controlfp(rounding, _MCW_RC);
		std::atomic<int> wrongMode(0);
		auto check = [&](int, int) { if ((_controlfp(0, 0) & _MCW_RC) != rounding) ++wrongMode; };
		JobSystemClass::Parallel_For(2000, 1, check);
		EXPECT_EQ(wrongMode.load(), 0);
	}
	_controlfp(original, _MCW_RC);
}

TEST(JobSystem, ThreadIndexIsUniqueAmongRunningChunks)
{
	JobSystemScope scope(12);
	std::atomic<int> users[JobSystemClass::MAX_THREADS] = {};
	std::atomic<int> conflicts(0);
	auto use = [&](int, int)
	{
		const int index = JobSystemClass::Get_Thread_Index();
		if (users[index].fetch_add(1) != 0)
			++conflicts;
		for (volatile int spin = 0; spin < 500; spin = spin + 1) {}
		users[index].fetch_sub(1);
	};
	JobSystemClass::Parallel_For(20000, 1, use);
	EXPECT_EQ(conflicts.load(), 0);
}

namespace
{
struct TaskData
{
	JobSystemClass::BackgroundTask task;
	int input = 0;
	int result = 0;
	int runs = 0;
	int threadIndex = -1;
	std::atomic<bool> *canEnd = nullptr;

	static void run(void *context)
	{
		TaskData &data = *static_cast<TaskData *>(context);
		if (data.canEnd)
			while (!data.canEnd->load()) std::this_thread::yield();
		for (int i = 0; i <= data.input; ++i)
			data.result += i;
		++data.runs;
		data.threadIndex = JobSystemClass::Get_Thread_Index();
	}
};
}

TEST(JobSystem, RunsEachBackgroundTaskOnce)
{
	for (int threadCount : { 2, 3, 12, 24 })
	{
		JobSystemScope scope(threadCount);
		for (int round = 0; round < 3000; ++round)
		{
			TaskData data[4];
			for (int i = 0; i < 4; ++i)
			{
				data[i].input = round + i;
				ASSERT_TRUE(JobSystemClass::Start_Background(data[i].task, &TaskData::run, &data[i]));
			}
			// Finish them in a different order now and then.
			for (int i = 0; i < 4; ++i)
			{
				TaskData &entry = data[round % 2 ? 3 - i : i];
				JobSystemClass::Finish_Background(entry.task);
				ASSERT_TRUE(entry.task.Is_Finished());
				ASSERT_EQ(entry.runs, 1);
				ASSERT_EQ(entry.result, entry.input * (entry.input + 1) / 2);
			}
		}
	}
}

TEST(JobSystem, RunsLoopsWhileBackgroundTasksRun)
{
	for (int threadCount : { 2, 4, 12 })
	{
		JobSystemScope scope(threadCount);
		std::atomic<bool> canEnd(false);
		TaskData data[JobSystemClass::MAX_BACKGROUND_TASKS];
		// Occupy all other threads. The loops have to end without them.
		for (int i = 0; i < threadCount - 1; ++i)
		{
			data[i].canEnd = &canEnd;
			ASSERT_TRUE(JobSystemClass::Start_Background(data[i].task, &TaskData::run, &data[i]));
		}
		for (int round = 0; round < 200; ++round)
		{
			CountVisits visit(100);
			JobSystemClass::Parallel_For(100, 1, visit);
			for (int i = 0; i < 100; ++i)
				ASSERT_EQ(visit.visits[i].load(), 1);
		}
		canEnd = true;
		for (int i = 0; i < threadCount - 1; ++i)
		{
			JobSystemClass::Finish_Background(data[i].task);
			EXPECT_EQ(data[i].runs, 1);
		}
	}
}

TEST(JobSystem, FinishesABackgroundTaskThatNoThreadHasBegunWith)
{
	JobSystemScope scope(2);
	std::atomic<bool> canEnd(false);
	TaskData blocker;
	blocker.canEnd = &canEnd;
	ASSERT_TRUE(JobSystemClass::Start_Background(blocker.task, &TaskData::run, &blocker));
	std::this_thread::sleep_for(std::chrono::milliseconds(50));

	TaskData data;
	data.input = 10;
	ASSERT_TRUE(JobSystemClass::Start_Background(data.task, &TaskData::run, &data));
	EXPECT_FALSE(data.task.Is_Finished());
	JobSystemClass::Finish_Background(data.task);
	EXPECT_EQ(data.result, 55);
	EXPECT_EQ(data.threadIndex, 0);

	canEnd = true;
	JobSystemClass::Finish_Background(blocker.task);
	EXPECT_EQ(blocker.threadIndex, 1);
}

TEST(JobSystem, RefusesBackgroundTasksThatNoThreadCanTake)
{
	TaskData data;
	EXPECT_FALSE(JobSystemClass::Start_Background(data.task, &TaskData::run, &data));
	EXPECT_TRUE(data.task.Is_Finished());

	JobSystemScope scope(2);
	std::atomic<bool> canEnd(false);
	TaskData tasks[JobSystemClass::MAX_BACKGROUND_TASKS + 2];
	int started = 0;
	for (TaskData &entry : tasks)
	{
		entry.canEnd = &canEnd;
		started += JobSystemClass::Start_Background(entry.task, &TaskData::run, &entry);
	}
	EXPECT_GE(started, JobSystemClass::MAX_BACKGROUND_TASKS);
	canEnd = true;
	for (TaskData &entry : tasks)
		JobSystemClass::Finish_Background(entry.task);
	int runs = 0;
	for (TaskData &entry : tasks)
		runs += entry.runs;
	EXPECT_EQ(runs, started);
}

TEST(JobSystem, UsesOneThreadPerPhysicalCoreByDefault)
{
	JobSystemScope scope(0);
	EXPECT_GE(JobSystemClass::Get_Physical_Core_Count(), 1);
	EXPECT_EQ(JobSystemClass::Get_Thread_Count(), JobSystemClass::Get_Physical_Core_Count());
	RecordProperty("PhysicalCores", JobSystemClass::Get_Physical_Core_Count());
}
