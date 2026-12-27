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

#include <benchmark/benchmark.h>
#include <math.h>
#include <vector>

#include "WWLib/jobsystem.h"
#include "WWMath/matrix3d.h"
#include "WWMath/vector3.h"

// Transforms skinned vertices like the renderer does for infantry: every vertex follows one bone.
// The argument is the number of threads. Divide the time of one thread by the time of n threads to get the speedup.
static void BM_JobSystemSkinning(benchmark::State &state)
{
	const int MeshCount = 400;
	const int VerticesPerMesh = 600;
	const int BoneCount = 20;

	std::vector<Matrix3D> bones(BoneCount);
	for (int i = 0; i < BoneCount; ++i)
	{
		bones[i].Make_Identity();
		bones[i].Rotate_Z(0.1f * i);
		bones[i].Translate(1.0f * i, 2.0f, 3.0f);
	}
	std::vector<Vector3> source(VerticesPerMesh);
	for (int i = 0; i < VerticesPerMesh; ++i)
		source[i].Set(0.01f * i, 0.02f * i, 0.03f * i);
	std::vector<Vector3> positions(MeshCount * VerticesPerMesh);
	std::vector<Vector3> normals(MeshCount * VerticesPerMesh);

	JobSystemClass::Init(static_cast<int>(state.range(0)));
	auto skin = [&](int begin, int end)
	{
		for (int mesh = begin; mesh < end; ++mesh)
		{
			for (int i = 0; i < VerticesPerMesh; ++i)
			{
				const Matrix3D &bone = bones[(i / 8 + mesh) % BoneCount];
				Matrix3D::Transform_Vector(bone, source[i], &positions[mesh * VerticesPerMesh + i]);
				Matrix3D::Rotate_Vector(bone, source[i], &normals[mesh * VerticesPerMesh + i]);
			}
		}
	};
	for (auto _ : state)
	{
		JobSystemClass::Parallel_For(MeshCount, 4, skin);
		benchmark::ClobberMemory();
	}
	JobSystemClass::Shutdown();
}
BENCHMARK(BM_JobSystemSkinning)->Arg(1)->Arg(2)->Arg(4)->Arg(6)->Arg(8)->Arg(12)->Arg(16)->Arg(24)->UseRealTime()->Unit(benchmark::kMicrosecond);

// Pure computation that hardly touches memory. Shows how well the job system itself scales, while the skinning benchmark
// is also limited by how fast the computer can write the vertices to memory.
static void BM_JobSystemCompute(benchmark::State &state)
{
	const int ItemCount = 2400;
	std::vector<float> results(ItemCount);

	JobSystemClass::Init(static_cast<int>(state.range(0)));
	auto compute = [&](int begin, int end)
	{
		for (int item = begin; item < end; ++item)
		{
			float value = 1.0f + item;
			for (int i = 0; i < 400; ++i)
				value = sqrtf(value * 1.5f + 1.0f);
			results[item] = value;
		}
	};
	for (auto _ : state)
	{
		JobSystemClass::Parallel_For(ItemCount, 20, compute);
		benchmark::ClobberMemory();
	}
	JobSystemClass::Shutdown();
}
BENCHMARK(BM_JobSystemCompute)->Arg(1)->Arg(2)->Arg(4)->Arg(6)->Arg(8)->Arg(12)->Arg(16)->Arg(24)->UseRealTime()->Unit(benchmark::kMicrosecond);

// The cost of starting and finishing a loop. Loops that take less time than this are not worth spreading.
static void BM_JobSystemOverhead(benchmark::State &state)
{
	JobSystemClass::Init(static_cast<int>(state.range(0)));
	auto nothing = [](int begin, int) { benchmark::DoNotOptimize(begin); };
	for (auto _ : state)
		JobSystemClass::Parallel_For(64, 1, nothing);
	JobSystemClass::Shutdown();
}
BENCHMARK(BM_JobSystemOverhead)->Arg(1)->Arg(4)->Arg(12)->Arg(24)->UseRealTime();
