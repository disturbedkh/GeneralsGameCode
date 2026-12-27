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

#include "Common/Diagnostic/SearchCheck.h"

#include "Common/Diagnostic/WriteDetector.h"
#include "Common/GlobalData.h"
#include "Common/Player.h"
#include "Common/ThingTemplate.h"
#include "GameLogic/AI.h"
#include "GameLogic/AIGuard.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Object.h"
#include "GameLogic/ObjectIter.h"
#include "GameLogic/PartitionManager.h"
#include "GameLogic/PolygonTrigger.h"
#include "GameLogic/ReadOnlySimulation.h"

#include "WWLib/jobsystem.h"

#include <vector>

Bool SearchCheck::s_isEnabled = FALSE;

namespace
{
const Int FRAMES_PER_UNIT_CHECK = 20;
const Int UNIT_CHECKS_PER_WRITE_CHECK = 10;
const Int SEARCHES_PER_WRITE_CHECK = 997;
const Int SEARCHES_PER_WRITE_CHECK_OF_UNITS = 100;
const Int UNIT_CHECKS_PER_SUMMARY = 10;
const Int MAX_REPORTED_DIFFERENCES = 50;

enum SearchType
{
	SEARCH_AS_HUMAN,
	SEARCH_AS_COMPUTER,
	SEARCH_AS_GUARD,
	SEARCH_AS_AREA_GUARD,
	SEARCH_TYPE_COUNT
};

struct Search
{
	Object *obj;
	SearchType type;
	Real range;
	const PolygonTrigger *area;
	Object *found;
};

typedef std::vector<Search> SearchVec;

AsciiString s_fileName;
FILE *s_file = nullptr;
ReadOnlySimulation *s_readOnly = nullptr;
Bool s_isDetecting = FALSE;

UnsignedInt s_searchCount = 0;
UnsignedInt s_searchFoundCount = 0;
UnsignedInt s_unitSearchCount = 0;
UnsignedInt s_unitSearchFoundCount = 0;
UnsignedInt s_unitCheckCount = 0;
UnsignedInt s_differenceCount = 0;
Int64 s_serialTime = 0;
Int64 s_parallelTime = 0;

Int64 getTime()
{
	Int64 time;
	QueryPerformanceCounter(reinterpret_cast<LARGE_INTEGER *>(&time));
	return time;
}

UnsignedInt getID(const Object *obj)
{
	return obj ? static_cast<UnsignedInt>(obj->getID()) : 0;
}

const char *getName(const Object *obj)
{
	return obj ? obj->getTemplate()->getName().str() : "nothing";
}

Bool canReportDifference()
{
	return ++s_differenceCount <= MAX_REPORTED_DIFFERENCES;
}

void writeWriters(const char *what)
{
	for (Int i = 0; i < WriteDetector::getWriterCount(); ++i)
	{
		const WriteDetector::Writer &writer = WriteDetector::getWriter(i);
		fprintf(s_file, "write frame %u %s count %u address %8.8X code", TheGameLogic->getFrame(), what, writer.count, writer.address);
		for (Int k = 0; k < WriteDetector::MAX_CALLERS && writer.code[k] != 0; ++k)
			fprintf(s_file, " %X", writer.code[k]);
		fprintf(s_file, "\n");
	}
	fflush(s_file);
}

// These are the searches of AIUpdateInterface::getNextMoodTarget and AIGuardMachine::lookForInnerTarget.
Object *findTarget(const Search &search)
{
	const Object *obj = search.obj;

	if (search.type == SEARCH_AS_HUMAN || search.type == SEARCH_AS_COMPUTER)
	{
		UnsignedInt flags = AI::CAN_ATTACK | AI::IGNORE_INSIGNIFICANT_BUILDINGS;
		if (obj->isKindOf(KINDOF_ATTACK_NEEDS_LINE_OF_SIGHT))
			flags |= AI::CAN_SEE;
		if (search.type == SEARCH_AS_HUMAN)
			flags |= AI::WITHIN_ATTACK_RANGE | AI::UNFOGGED;
		else
			flags |= AI::ATTACK_BUILDINGS;
		return TheAI->findClosestEnemy(obj, search.range, flags, search.obj->getAIUpdateInterface()->getAttackInfo());
	}

	PartitionFilterRelationship filterEnemies(obj, PartitionFilterRelationship::ALLOW_ENEMIES);
	PartitionFilterPossibleToAttack filterAttack(ATTACK_NEW_TARGET, obj, CMD_FROM_AI);
	PartitionFilterSameMapStatus filterMapStatus(obj);
	PartitionFilterPolygonTrigger filterArea(search.area);
	PartitionFilter *filters[5];
	Int count = 0;
	filters[count++] = &filterEnemies;
	filters[count++] = &filterAttack;
	filters[count++] = &filterMapStatus;
	if (search.type == SEARCH_AS_AREA_GUARD)
		filters[count++] = &filterArea;
	filters[count++] = nullptr;
	return ThePartitionManager->getClosestObject(obj->getPosition(), search.range, FROM_CENTER_2D, filters);
}

struct FindTargets
{
	SearchVec *searches;

	void operator()(int begin, int end)
	{
		for (int i = begin; i < end; ++i)
			(*searches)[i].found = findTarget((*searches)[i]);
	}
};

void collectSearches(SearchVec &searches)
{
	const PolygonTrigger *area = PolygonTrigger::getFirstPolygonTrigger();

	for (Object *obj = TheGameLogic->getFirstObject(); obj != nullptr; obj = obj->getNextObject())
	{
		if (obj->getAIUpdateInterface() == nullptr || obj->getControllingPlayer() == nullptr || obj->isEffectivelyDead())
			continue;

		for (Int type = 0; type < SEARCH_TYPE_COUNT; ++type)
		{
			Search search;
			search.obj = obj;
			search.type = static_cast<SearchType>(type);
			search.range = type == SEARCH_AS_HUMAN || type == SEARCH_AS_COMPUTER
				? TheAI->getAdjustedVisionRangeForObject(obj, AI_VISIONFACTOR_OWNERTYPE | AI_VISIONFACTOR_MOOD)
				: AIGuardMachine::getStdGuardRange(obj);
			search.area = area;
			search.found = nullptr;

			if (type == SEARCH_AS_AREA_GUARD)
			{
				if (area == nullptr)
					continue;
				area = area->getNext() ? area->getNext() : PolygonTrigger::getFirstPolygonTrigger();
			}
			if (search.range > 0.0f)
				searches.push_back(search);
		}
	}
}

void checkUnits()
{
	ReadOnlySimulation readOnly;

	SearchVec expected;
	collectSearches(expected);
	SearchVec searches = expected;
	const Int count = static_cast<Int>(searches.size());

	FindTargets findTargets;
	const Int64 startTime = getTime();
	findTargets.searches = &expected;
	findTargets(0, count);
	const Int64 serialEndTime = getTime();
	findTargets.searches = &searches;
	JobSystemClass::Parallel_For(count, 8, findTargets);
	const Int64 parallelEndTime = getTime();

	s_serialTime += serialEndTime - startTime;
	s_parallelTime += parallelEndTime - serialEndTime;
	s_unitSearchCount += count;

	for (Int i = 0; i < count; ++i)
	{
		if (expected[i].found != nullptr)
			++s_unitSearchFoundCount;
		if (searches[i].found != expected[i].found && canReportDifference())
		{
			fprintf(s_file, "difference frame %u unit %u %s type %d found %u %s instead of %u %s\n", TheGameLogic->getFrame(),
				getID(searches[i].obj), getName(searches[i].obj), searches[i].type,
				getID(searches[i].found), getName(searches[i].found), getID(expected[i].found), getName(expected[i].found));
			fflush(s_file);
		}
	}

	// This is slow, so a part of the searches must do.
	if (count > 0 && s_unitCheckCount % UNIT_CHECKS_PER_WRITE_CHECK == 0 && WriteDetector::start())
	{
		const Int step = count / SEARCHES_PER_WRITE_CHECK_OF_UNITS + 1;
		for (Int i = s_unitCheckCount / UNIT_CHECKS_PER_WRITE_CHECK % step; i < count; i += step)
			findTargets(i, i + 1);
		WriteDetector::stop();
		writeWriters("units");
	}
	++s_unitCheckCount;
}

void writeSummary()
{
	Int64 frequency;
	QueryPerformanceFrequency(reinterpret_cast<LARGE_INTEGER *>(&frequency));

	const UnsignedInt count = std::max<UnsignedInt>(s_unitSearchCount, 1);
	const double serialTime = s_serialTime * 1000000.0 / frequency;
	const double parallelTime = s_parallelTime * 1000000.0 / frequency;
	fprintf(s_file, "summary frame %u differences %u searches %u found %u unit-searches %u found %u threads %d microseconds-per-unit-search %.3f in-parallel %.3f\n",
		TheGameLogic->getFrame(), s_differenceCount, s_searchCount, s_searchFoundCount, s_unitSearchCount, s_unitSearchFoundCount,
		JobSystemClass::Get_Thread_Count(), serialTime / count, parallelTime / count);
	fflush(s_file);
}

} // namespace

void SearchCheck::setFileName(const char *fileName)
{
	s_fileName = fileName;
	s_isEnabled = TRUE;
}

void SearchCheck::onLogicFrameDone()
{
	if (!s_isEnabled || s_file == nullptr || !TheGameLogic->isInGame() || TheGameLogic->isInShellGame())
		return;

	if (TheGameLogic->getFrame() % FRAMES_PER_UNIT_CHECK != 0)
		return;

	checkUnits();
	if (s_unitCheckCount % UNIT_CHECKS_PER_SUMMARY == 0)
		writeSummary();
}

void SearchCheck::beginReadOnlySearch()
{
	if (s_file == nullptr)
	{
		s_file = fopen(s_fileName.str(), "w");
		if (s_file == nullptr)
		{
			printf("Cannot write the search check \"%s\"\n", s_fileName.str());
			s_isEnabled = FALSE;
		}
	}

	s_isDetecting = s_file != nullptr && s_searchCount % SEARCHES_PER_WRITE_CHECK == 0;
	s_readOnly = new ReadOnlySimulation;
	if (s_isDetecting)
		s_isDetecting = WriteDetector::start();
}

void SearchCheck::endReadOnlySearch()
{
	if (s_isDetecting)
	{
		WriteDetector::stop();
		writeWriters("search");
	}
	delete s_readOnly;
	s_readOnly = nullptr;
	++s_searchCount;
}

void SearchCheck::compareSearch(Object *expected, Real expectedDist, SimpleObjectIterator *expectedIter,
	Object *found, Real foundDist, SimpleObjectIterator *foundIter)
{
	Bool isEqual = expected == found && expectedDist == foundDist;
	if (found != nullptr || (foundIter != nullptr && foundIter->getCount() > 0))
		++s_searchFoundCount;

	if (isEqual && foundIter != nullptr)
	{
		Object *expectedObj;
		Object *foundObj;
		Real expectedNumeric = 0.0f;
		Real foundNumeric = 0.0f;
		isEqual = expectedIter->getCount() == foundIter->getCount();
		expectedObj = expectedIter->firstWithNumeric(&expectedNumeric);
		foundObj = foundIter->firstWithNumeric(&foundNumeric);
		while (isEqual && expectedObj != nullptr)
		{
			isEqual = expectedObj == foundObj && expectedNumeric == foundNumeric;
			expectedObj = expectedIter->nextWithNumeric(&expectedNumeric);
			foundObj = foundIter->nextWithNumeric(&foundNumeric);
		}
	}

	if (!isEqual && s_file != nullptr && canReportDifference())
	{
		fprintf(s_file, "difference frame %u search %u found %u %s instead of %u %s, count %d instead of %d\n", TheGameLogic->getFrame(),
			s_searchCount, getID(expected), getName(expected), getID(found), getName(found),
			expectedIter ? expectedIter->getCount() : 0, foundIter ? foundIter->getCount() : 0);
		fflush(s_file);
	}
}
