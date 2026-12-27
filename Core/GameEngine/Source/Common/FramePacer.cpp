/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2025 Electronic Arts Inc.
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

#include "Common/FramePacer.h"

#include "GameClient/Display.h"
#include "GameClient/View.h"

#include "GameLogic/GameLogic.h"
#include "GameLogic/ScriptEngine.h"

#include "GameNetwork/NetworkDefs.h"
#include "GameNetwork/NetworkInterface.h"

#include <Utility/algorithm_adapter.h>


FramePacer* TheFramePacer = nullptr;

FramePacer::FramePacer()
{
	// Set the time slice size to 1 ms.
	timeBeginPeriod(1);

	m_gameSpeedFPS = BaseFps;
	m_maxFPS = BaseFps;
	m_logicTimeScaleFPS = LOGICFRAMES_PER_SECOND;
	m_updateTime = 1.0f / (Real)BaseFps; // initialized to something to avoid division by zero on first use
	m_logicFramePhase = 1.0f;
	m_logicFrameTime = 1.0f;
	m_baseFrameTime = 0.0f;
	m_baseFrameElapsed = TRUE;
	m_enableFpsLimit = FALSE;
	m_enableLogicTimeScale = FALSE;
	m_isTimeFrozen = FALSE;
	m_isGameHalted = FALSE;
}

FramePacer::~FramePacer()
{
	// Restore the previous time slice for Windows.
	timeEndPeriod(1);
}

void FramePacer::update()
{
	// Uses a high resolution counter to cap the frame rate more accurately to the desired limit than retail did.
	const UnsignedInt maxFps = getActualFramesPerSecondLimit();
	m_updateTime = m_frameRateLimit.wait(maxFps);

	// The tolerance makes sure that every update is a base frame when updating at the base frame rate.
	const Real tolerance = 0.01f;
	m_baseFrameTime += std::min(getBaseOverUpdateFpsRatio(), 1.0f);
	m_baseFrameElapsed = m_baseFrameTime >= 1.0f - tolerance;
	if (m_baseFrameElapsed)
	{
		m_baseFrameTime = std::max(m_baseFrameTime - 1.0f, 0.0f);
	}

	if (TheGameLogic != nullptr)
	{
		// Set or advance the logic frame phase by the render step that the next update will draw.
		// It is capped at a whole logic frame, because the render steps in between can add up to more than one.
		// Consumers are expected to interpolate towards the next logic frame and not extrapolate past it.
		const Real timeScale = getActualLogicTimeScaleOverFpsRatio();

		if (TheGameLogic->hasUpdated())
		{
			// The logic update is late by a part of a render step when the render rate is not a multiple of the logic
			// rate. That part belongs to the new logic frame. Anything longer than a render step is a stall instead.
			const Real lateTime = m_logicFrameTime - 1.0f;
			m_logicFrameTime = (lateTime > 0.0f && lateTime < timeScale) ? lateTime : 0.0f;
		}

		m_logicFrameTime += timeScale;
		m_logicFramePhase = std::min(m_logicFrameTime, 1.0f);
	}
}

void FramePacer::reset()
{
	m_frameRateLimit.reset();
	m_updateTime = 1.0f / (Real)getActualFramesPerSecondLimit();
	m_logicFramePhase = 1.0f;
	m_logicFrameTime = 1.0f;
	m_baseFrameTime = 0.0f;
	m_baseFrameElapsed = TRUE;
}

void FramePacer::setGameSpeedFps( Int fps )
{
	m_gameSpeedFPS = std::max(fps, 1);

	const Int renderFps = getUserRenderFpsLimit();

	if (renderFps <= 0)
	{
		// The logic update is bound to the render update as per the original game behavior.
		enableLogicTimeScale(FALSE);
		setFramesPerSecondLimit(m_gameSpeedFPS);
	}
	else
	{
		// A game speed above the render limit is how the game setup asks for an uncapped game. The logic update
		// is then bound to the render update as well.
		setFramesPerSecondLimit(std::max(renderFps, m_gameSpeedFPS));
		setLogicTimeScaleFps(m_gameSpeedFPS);
		enableLogicTimeScale(m_gameSpeedFPS <= renderFps);
	}
}

Int FramePacer::getGameSpeedFps() const
{
	return m_gameSpeedFPS;
}

void FramePacer::refreshRenderFpsLimit()
{
	setGameSpeedFps(m_gameSpeedFPS);
}

Int FramePacer::getUserRenderFpsLimit() const
{
	if (TheGlobalData->m_renderFpsLimit != RenderFpsSetting_Auto)
		return TheGlobalData->m_renderFpsLimit;

	const Int refreshRate = TheDisplay != nullptr ? TheDisplay->getRefreshRate() : 0;
	const Int unknownRefreshRate = 60;
	return refreshRate > 0 ? std::max<Int>(refreshRate, BaseFps) : unknownRefreshRate;
}

void FramePacer::setFramesPerSecondLimit( Int fps )
{
	DEBUG_LOG(("FramePacer::setFramesPerSecondLimit() - setting max fps to %d (TheGlobalData->m_useFpsLimit == %d)", fps, TheGlobalData->m_useFpsLimit));
	m_maxFPS = fps;
}

Int FramePacer::getFramesPerSecondLimit()  const
{
	return m_maxFPS;
}

void FramePacer::enableFramesPerSecondLimit( Bool enable )
{
	m_enableFpsLimit = enable;
}

Bool FramePacer::isFramesPerSecondLimitEnabled() const
{
	return m_enableFpsLimit;
}

Bool FramePacer::isActualFramesPerSecondLimitEnabled() const
{
	Bool allowFpsLimit = true;

	allowFpsLimit &= !isScriptedFastTime();

	if (TheGameLogic != nullptr)
	{
#if defined(_ALLOW_DEBUG_CHEATS_IN_RELEASE)
		allowFpsLimit &= !(!TheGameLogic->isGamePaused() && TheGlobalData->m_TiVOFastMode);
#else	//always allow this cheat key if we're in a replay game.
		allowFpsLimit &= !(!TheGameLogic->isGamePaused() && TheGlobalData->m_TiVOFastMode && TheGameLogic->isInReplayGame());
#endif
	}

	allowFpsLimit &= TheGlobalData->m_useFpsLimit;
	allowFpsLimit &= isFramesPerSecondLimitEnabled();

	return allowFpsLimit;
}

Bool FramePacer::isScriptedFastTime() const
{
	return TheTacticalView != nullptr && (TheTacticalView->getTimeMultiplier() > 1 || TheScriptEngine->isTimeFast());
}

Int FramePacer::getActualFramesPerSecondLimit() const
{
	return isActualFramesPerSecondLimitEnabled() ? getFramesPerSecondLimit() : RenderFpsPreset::UncappedFpsValue;
}

Real FramePacer::getUpdateTime()  const
{
	return m_updateTime;
}

Real FramePacer::getUpdateFps()  const
{
	return 1.0f / m_updateTime;
}

Real FramePacer::getBaseOverUpdateFpsRatio(Real minUpdateFps)
{
	// Update fps is floored to default 5 fps, 200 ms.
	// Useful to prevent insane ratios on frame spikes/stalls.
	return (Real)BaseFps / std::max(getUpdateFps(), minUpdateFps);
}

Bool FramePacer::hasBaseFrameElapsed() const
{
	return m_baseFrameElapsed;
}

void FramePacer::setTimeFrozen(Bool frozen)
{
	m_isTimeFrozen = frozen;
}

void FramePacer::setGameHalted(Bool halted)
{
	m_isGameHalted = halted;
}

Bool FramePacer::isTimeFrozen() const
{
	return m_isTimeFrozen;
}

Bool FramePacer::isGameHalted() const
{
	return m_isGameHalted;
}

Bool FramePacer::isLogicFastForwarding() const
{
#if defined(_ALLOW_DEBUG_CHEATS_IN_RELEASE)
	return TheGlobalData->m_TiVOFastMode;
#else
	return TheGlobalData->m_TiVOFastMode && TheGameLogic->isInReplayGame();
#endif
}

void FramePacer::setLogicTimeScaleFps( Int fps )
{
	m_logicTimeScaleFPS = fps;
}

Int FramePacer::getLogicTimeScaleFps() const
{
	return m_logicTimeScaleFPS;
}

void FramePacer::enableLogicTimeScale( Bool enable )
{
	m_enableLogicTimeScale = enable;
}

Bool FramePacer::isLogicTimeScaleEnabled() const
{
	return m_enableLogicTimeScale;
}

Int FramePacer::getActualLogicTimeScaleFps(LogicTimeQueryFlags flags) const
{
	if (m_isTimeFrozen && (flags & IgnoreFrozenTime) == 0)
	{
		return 0;
	}

	if (m_isGameHalted && (flags & IgnoreHaltedGame) == 0)
	{
		return 0;
	}

	if (TheNetwork != nullptr)
	{
		return TheNetwork->getFrameRate();
	}

	if (isLogicTimeScaleEnabled() && !isLogicFastForwarding() && !isScriptedFastTime())
	{
		return getLogicTimeScaleFps();
	}

	// Returns uncapped value to align with the render update as per the original game behavior.
	return RenderFpsPreset::UncappedFpsValue;
}

Real FramePacer::getActualLogicTimeScaleRatio(LogicTimeQueryFlags flags) const
{
	return (Real)getActualLogicTimeScaleFps(flags) / LOGICFRAMES_PER_SECONDS_REAL;
}

Real FramePacer::getActualLogicTimeScaleOverFpsRatio(LogicTimeQueryFlags flags) const
{
	// Clamps ratio to min 1, because the logic frame rate is currently capped by the render frame rate.
	return std::min((Real)getActualLogicTimeScaleFps(flags) / getUpdateFps(), 1.0f);
}

Real FramePacer::getLogicTimeStepSeconds(LogicTimeQueryFlags flags) const
{
	return SECONDS_PER_LOGICFRAME_REAL * getActualLogicTimeScaleOverFpsRatio(flags);
}

Real FramePacer::getLogicTimeStepMilliseconds(LogicTimeQueryFlags flags) const
{
	return MSEC_PER_LOGICFRAME_REAL * getActualLogicTimeScaleOverFpsRatio(flags);
}

Real FramePacer::getLogicFramePhase() const
{
	return m_logicFramePhase;
}
