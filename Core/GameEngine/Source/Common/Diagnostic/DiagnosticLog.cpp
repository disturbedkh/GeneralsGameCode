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

#include "Common/Diagnostic/DiagnosticLog.h"

#include "Common/GlobalData.h"
#include "Common/version.h"
#include "GameClient/ClientInstance.h"
#include "WWDebug/wwdebug.h"

namespace
{
const UnsignedInt BytesPerMB = 1024 * 1024;
const UnsignedInt MaxLineCount = 5000;
const UnsignedInt UpdateIntervalMS = 1000;
const UnsignedInt ReportStepMB = 256;
const UnsignedInt LowAddressSpaceMB = 256;

FILE *s_file = nullptr;
char s_fileBuffer[4096]; // Is provided to the file, so that printing never needs to allocate memory.
UnsignedInt s_startTime = 0;
UnsignedInt s_lineCount = 0;
UnsignedInt s_lastUpdateTime = 0;
UnsignedInt s_peakUsedMB = 0;
UnsignedInt s_nextReportMB = 0;
Bool s_reportedLowAddressSpace = FALSE;
Bool s_reportedAllocationFailure = FALSE;

struct AddressSpace
{
	UnsignedInt totalMB;
	UnsignedInt usedMB;
	UnsignedInt availableMB;
};

AddressSpace getAddressSpace()
{
	MEMORYSTATUS status;
	status.dwLength = sizeof(status);
	::GlobalMemoryStatus(&status);

	AddressSpace space;
	space.totalMB = static_cast<UnsignedInt>(status.dwTotalVirtual / BytesPerMB);
	space.usedMB = static_cast<UnsignedInt>((status.dwTotalVirtual - status.dwAvailVirtual) / BytesPerMB);
	space.availableMB = static_cast<UnsignedInt>(status.dwAvailVirtual / BytesPerMB);
	return space;
}

// An allocation fails when no single free block is large enough, which can happen long before the address space is used up.
UnsignedInt getLargestFreeBlockMB()
{
	SYSTEM_INFO info;
	::GetSystemInfo(&info);

	const char *address = static_cast<const char *>(info.lpMinimumApplicationAddress);
	const char *const addressEnd = static_cast<const char *>(info.lpMaximumApplicationAddress);
	size_t largestSize = 0;
	MEMORY_BASIC_INFORMATION region;

	while (address < addressEnd && ::VirtualQuery(address, &region, sizeof(region)) == sizeof(region))
	{
		if (region.State == MEM_FREE && region.RegionSize > largestSize)
			largestSize = region.RegionSize;

		address = static_cast<const char *>(region.BaseAddress) + region.RegionSize;
	}

	return static_cast<UnsignedInt>(largestSize / BytesPerMB);
}

void handleReleaseMessage(DebugType type, const char *message)
{
	const char *prefix = "";
	if (type == WWDEBUG_TYPE_WARNING)
		prefix = "WARNING: ";
	else if (type == WWDEBUG_TYPE_ERROR)
		prefix = "ERROR: ";

	DiagnosticLog::print("%s%s", prefix, message);
}

} // namespace

void DiagnosticLog::open()
{
	// Replay simulation can run many headless processes at once. These have no display and would all share one file.
	if (s_file != nullptr || TheGlobalData->m_headless)
		return;

	char suffix[32];
	suffix[0] = 0;
	if (rts::ClientInstance::getInstanceId() > 1u)
	{
		snprintf(suffix, ARRAY_SIZE(suffix), "_Instance%.2u", rts::ClientInstance::getInstanceId());
	}

	AsciiString path;
	AsciiString prevPath;
	path.format("%sDiagnosticLog%s.txt", TheGlobalData->getPath_UserData().str(), suffix);
	prevPath.format("%sDiagnosticLogPrev%s.txt", TheGlobalData->getPath_UserData().str(), suffix);

	remove(prevPath.str());
	rename(path.str(), prevPath.str());

	s_file = fopen(path.str(), "w");
	if (s_file == nullptr)
		return;

	setvbuf(s_file, s_fileBuffer, _IOFBF, sizeof(s_fileBuffer));
	s_startTime = timeGetTime();
	s_lineCount = 0;

	WWDebug_Install_Message_Handler(handleReleaseMessage);

	SYSTEMTIME time;
	::GetLocalTime(&time);
	print("Log opened %04d-%02d-%02d %02d:%02d:%02d. Times are in seconds since then.",
		time.wYear, time.wMonth, time.wDay, time.wHour, time.wMinute, time.wSecond);
	print("Game version %s, revision %s", TheVersion->getAsciiVersion().str(), TheVersion->getAsciiGitShortHash().str());

	const AddressSpace space = getAddressSpace();
	print("Address space: %u MB available to the game, %u MB used", space.totalMB, space.usedMB);
	s_peakUsedMB = space.usedMB;
	s_nextReportMB = (space.usedMB / ReportStepMB + 1) * ReportStepMB;
}

void DiagnosticLog::close()
{
	if (s_file == nullptr)
		return;

	print("Log closed normally. Highest address space use seen: %u MB", s_peakUsedMB);
	WWDebug_Install_Message_Handler(nullptr);

	fclose(s_file);
	s_file = nullptr;
}

void DiagnosticLog::print(const char *format, ...)
{
	if (s_file == nullptr || s_lineCount >= MaxLineCount)
		return;

	++s_lineCount;

	char buffer[1024];
	va_list args;
	va_start(args, format);
	vsnprintf(buffer, ARRAY_SIZE(buffer), format, args);
	va_end(args);
	buffer[ARRAY_SIZE(buffer) - 1] = 0;

	const UnsignedInt time = timeGetTime() - s_startTime;
	fprintf(s_file, "%6u.%03u  %s\n", time / 1000, time % 1000, buffer);

	if (s_lineCount == MaxLineCount)
		fprintf(s_file, "The line limit is reached. Nothing more is logged.\n");

	// Flush every line, because the most interesting ones are followed by a crash.
	fflush(s_file);
}

void DiagnosticLog::updateAddressSpaceUse()
{
	if (s_file == nullptr)
		return;

	const UnsignedInt now = timeGetTime();
	if (now - s_lastUpdateTime < UpdateIntervalMS)
		return;

	s_lastUpdateTime = now;

	const AddressSpace space = getAddressSpace();
	if (space.usedMB > s_peakUsedMB)
		s_peakUsedMB = space.usedMB;

	if (space.usedMB >= s_nextReportMB)
	{
		s_nextReportMB = (space.usedMB / ReportStepMB + 1) * ReportStepMB;
		print("Address space: %u of %u MB used", space.usedMB, space.totalMB);
	}

	if (!s_reportedLowAddressSpace && space.availableMB < LowAddressSpaceMB)
	{
		s_reportedLowAddressSpace = TRUE;
		print("WARNING: Address space is almost used up: %u of %u MB used, largest free block %u MB",
			space.usedMB, space.totalMB, getLargestFreeBlockMB());
	}
}

void DiagnosticLog::onAllocationFailed(size_t numBytes)
{
	// The first failure is the interesting one. Usually the game does not survive it.
	if (s_file == nullptr || s_reportedAllocationFailure)
		return;

	s_reportedAllocationFailure = TRUE;

	const AddressSpace space = getAddressSpace();
	print("ERROR: Allocating %u bytes failed: %u of %u MB address space used, largest free block %u MB",
		static_cast<UnsignedInt>(numBytes), space.usedMB, space.totalMB, getLargestFreeBlockMB());
}
