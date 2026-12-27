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

#include "Common/Diagnostic/SimulationTrace.h"

#include "Common/GameEngine.h"
#include "Common/GlobalData.h"
#include "Common/PlayerList.h"
#include "Common/Player.h"
#include "Common/RandomValue.h"
#include "Common/ThingTemplate.h"
#include "Common/XferCRC.h"
#include "GameLogic/AI.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Module/BodyModule.h"
#include "GameLogic/Object.h"
#include "GameLogic/PartitionManager.h"
#include "GameLogic/Pathfinder/Path.h"
#include "GameLogic/Pathfinder/PathNode.h"

namespace
{
AsciiString s_fileName;
Int s_detailFrame = -1;
Int s_frameCount = 0;
Int s_framesWritten = 0;
FILE *s_file = nullptr;
Bool s_failed = FALSE;

UnsignedInt getSnapshotCRC(Snapshot *snapshot)
{
	XferCRC xfer;
	xfer.open("SimulationTrace");
	xfer.xferSnapshot(snapshot);
	xfer.close();
	return xfer.getCRC();
}

UnsignedInt getObjectsCRC(Int &objectCount)
{
	XferCRC xfer;
	xfer.open("SimulationTrace");
	for (Object *obj = TheGameLogic->getFirstObject(); obj != nullptr; obj = obj->getNextObject())
	{
		xfer.xferSnapshot(obj);
		++objectCount;
	}
	xfer.close();
	return xfer.getCRC();
}

UnsignedInt getMoneyCRC()
{
	XferCRC xfer;
	xfer.open("SimulationTrace");
	for (Int i = 0; i < ThePlayerList->getPlayerCount(); ++i)
	{
		UnsignedInt money = ThePlayerList->getNthPlayer(i)->getMoney()->countMoney();
		xfer.xferUnsignedInt(&money);
	}
	xfer.close();
	return xfer.getCRC();
}

// Returns the number of path nodes.
Int xferPath(XferCRC &xfer, Object *obj)
{
	AIUpdateInterface *ai = obj->getAIUpdateInterface();
	Path *path = ai ? ai->getPath() : nullptr;
	if (path == nullptr)
		return 0;

	Int nodeCount = 0;
	for (const PathNode *node = path->getFirstNode(); node != nullptr; node = node->getNext())
	{
		Coord3D pos = *node->getPosition();
		Int layer = node->getLayer();
		Real optimizedDistance = 0.0f;
		Bool isOptimized = node->getNextOptimized(nullptr, &optimizedDistance) != nullptr;

		xfer.xferCoord3D(&pos);
		xfer.xferInt(&layer);
		xfer.xferBool(&isOptimized);
		if (isOptimized)
			xfer.xferReal(&optimizedDistance);
		++nodeCount;
	}

	// The owner makes sure that a path that moves from one unit to another is a difference too.
	UnsignedInt id = obj->getID();
	xfer.xferUnsignedInt(&id);
	return nodeCount;
}

UnsignedInt getPathsCRC()
{
	XferCRC xfer;
	xfer.open("SimulationTrace");
	for (Object *obj = TheGameLogic->getFirstObject(); obj != nullptr; obj = obj->getNextObject())
	{
		xferPath(xfer, obj);
	}
	xfer.close();
	return xfer.getCRC();
}

void writeObjects()
{
	for (Object *obj = TheGameLogic->getFirstObject(); obj != nullptr; obj = obj->getNextObject())
	{
		// The exact bits of the position are part of the checksum. The readable values are rounded.
		const Coord3D *pos = obj->getPosition();
		const Player *player = obj->getControllingPlayer();
		XferCRC pathXfer;
		pathXfer.open("SimulationTrace");
		const Int pathNodeCount = xferPath(pathXfer, obj);
		pathXfer.close();

		fprintf(s_file, "object %u %s player %d crc %8.8X position %.4f %.4f %.4f angle %.5f health %.3f path %d %8.8X\n",
			static_cast<UnsignedInt>(obj->getID()), obj->getTemplate()->getName().str(), player ? player->getPlayerIndex() : -1,
			getSnapshotCRC(obj), pos->x, pos->y, pos->z, obj->getOrientation(), obj->getBodyModule()->getHealth(),
			pathNodeCount, pathXfer.getCRC());
	}
}

} // namespace

void SimulationTrace::setFileName(const char *fileName)
{
	s_fileName = fileName;
}

Bool SimulationTrace::isEnabled()
{
	return !s_fileName.isEmpty();
}

void SimulationTrace::setDetailFrame(Int frame)
{
	s_detailFrame = frame;
}

void SimulationTrace::setFrameCount(Int frameCount)
{
	s_frameCount = frameCount;
}

void SimulationTrace::onLogicFrameDone()
{
	if (s_fileName.isEmpty() || s_failed || isFinished())
		return;

	if (!TheGameLogic->isInGame() || TheGameLogic->isInShellGame())
		return;

	if (s_file == nullptr)
	{
		s_file = fopen(s_fileName.str(), "w");
		if (s_file == nullptr)
		{
			printf("Cannot write the simulation trace \"%s\"\n", s_fileName.str());
			s_failed = TRUE;
			return;
		}
		fprintf(s_file, "# frame count objects random partition players ai money paths\n");
	}

	const Int frame = static_cast<Int>(TheGameLogic->getFrame());
	Int objectCount = 0;
	const UnsignedInt objectsCRC = getObjectsCRC(objectCount);
	fprintf(s_file, "%d %d %8.8X %8.8X %8.8X %8.8X %8.8X %8.8X %8.8X\n", frame, objectCount, objectsCRC,
		GetGameLogicRandomSeedCRC(), getSnapshotCRC(ThePartitionManager), getSnapshotCRC(ThePlayerList),
		getSnapshotCRC(TheAI), getMoneyCRC(), getPathsCRC());

	if (frame == s_detailFrame)
		writeObjects();

	++s_framesWritten;

	if (isFinished())
	{
		close();

		// Replay simulation without a window checks isFinished by itself.
		if (!TheGlobalData->m_headless)
			TheGameEngine->setQuitting(TRUE);
	}
}

Bool SimulationTrace::isFinished()
{
	return s_frameCount > 0 && s_framesWritten >= s_frameCount;
}

void SimulationTrace::close()
{
	if (s_file == nullptr)
		return;

	fclose(s_file);
	s_file = nullptr;
}
