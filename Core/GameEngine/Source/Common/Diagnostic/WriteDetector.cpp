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

#include "Common/Diagnostic/WriteDetector.h"

#if defined(_WIN32) && defined(_M_IX86) && !(defined(_MSC_VER) && _MSC_VER < 1300)

#include <algorithm>
#include <vector>

namespace
{
const UnsignedInt PAGE_SIZE_BYTES = 4096;
const UnsignedInt TRAP_FLAG = 0x100;

struct Region
{
	UnsignedInt begin;
	UnsignedInt end;
	DWORD protection;
};

// The exception handler must not write to memory that is protected, so everything it changes is in memory of its own.
struct State
{
	Bool isActive;
	DWORD threadId;
	UnsignedInt codeBegin;
	UnsignedInt codeEnd;
	UnsignedInt imageBase;
	Int openPageCount;
	UnsignedInt openPages[8];
	Int writerCount;
	WriteDetector::Writer writers[WriteDetector::MAX_WRITERS];
};

State *s_state = nullptr;
void *s_handler = nullptr;
std::vector<Region> s_regions;

DWORD getProtection(UnsignedInt address)
{
	std::vector<Region>::const_iterator it = s_regions.begin();
	for (; it != s_regions.end(); ++it)
	{
		if (address >= it->begin && address < it->end)
			return it->protection;
	}
	return 0;
}

void recordWriter(const CONTEXT &context, UnsignedInt address)
{
	UnsignedInt code[WriteDetector::MAX_CALLERS] = { 0 };
	Int codeCount = 0;
	code[codeCount++] = context.Eip - s_state->imageBase;

	// The callers cannot be told exactly without debug information. Take everything on the stack that points behind a call.
	const UnsignedInt *stack = reinterpret_cast<const UnsignedInt *>(context.Esp);
	const NT_TIB *tib = reinterpret_cast<const NT_TIB *>(NtCurrentTeb());
	const UnsignedInt *stackEnd = static_cast<const UnsignedInt *>(tib->StackBase);
	for (; stack < stackEnd && codeCount < WriteDetector::MAX_CALLERS; ++stack)
	{
		const UnsignedInt value = *stack;
		if (value < s_state->codeBegin + 7 || value >= s_state->codeEnd)
			continue;

		const UnsignedByte *next = reinterpret_cast<const UnsignedByte *>(value);
		const Bool isDirectCall = next[-5] == 0xE8;
		const Bool isIndirectCall = (next[-2] == 0xFF && (next[-1] & 0x38) == 0x10) || (next[-3] == 0xFF && (next[-2] & 0x38) == 0x10)
			|| (next[-6] == 0xFF && (next[-5] & 0x38) == 0x10);
		if (isDirectCall || isIndirectCall)
			code[codeCount++] = value - s_state->imageBase;
	}

	for (Int i = 0; i < s_state->writerCount; ++i)
	{
		WriteDetector::Writer &writer = s_state->writers[i];
		if (writer.code[0] == code[0] && writer.code[1] == code[1] && writer.code[2] == code[2])
		{
			++writer.count;
			return;
		}
	}

	if (s_state->writerCount < WriteDetector::MAX_WRITERS)
	{
		WriteDetector::Writer &writer = s_state->writers[s_state->writerCount++];
		writer.count = 1;
		writer.address = address;
		for (Int i = 0; i < WriteDetector::MAX_CALLERS; ++i)
			writer.code[i] = code[i];
	}
}

LONG WINAPI onException(EXCEPTION_POINTERS *info)
{
	if (s_state == nullptr || !s_state->isActive)
		return EXCEPTION_CONTINUE_SEARCH;

	const EXCEPTION_RECORD &record = *info->ExceptionRecord;
	const Bool isWatchedThread = ::GetCurrentThreadId() == s_state->threadId;
	DWORD oldProtection;

	if (record.ExceptionCode == EXCEPTION_ACCESS_VIOLATION && record.ExceptionInformation[0] == 1)
	{
		const UnsignedInt address = record.ExceptionInformation[1];
		const UnsignedInt page = address & ~(PAGE_SIZE_BYTES - 1);
		const DWORD protection = getProtection(address);
		if (protection == 0)
			return EXCEPTION_CONTINUE_SEARCH;

		// Other threads are not watched. Their page simply stays writable.
		if (::VirtualProtect(reinterpret_cast<void *>(page), PAGE_SIZE_BYTES, protection, &oldProtection) == 0)
			return EXCEPTION_CONTINUE_SEARCH;
		if (!isWatchedThread || s_state->openPageCount >= ARRAY_SIZE(s_state->openPages))
			return EXCEPTION_CONTINUE_EXECUTION;

		// Repeat the instruction and stop right after it to protect the page again. An instruction that writes across the end
		// of a page gets here twice.
		if (s_state->openPageCount == 0)
			recordWriter(*info->ContextRecord, address);
		s_state->openPages[s_state->openPageCount++] = page;
		info->ContextRecord->EFlags |= TRAP_FLAG;
		return EXCEPTION_CONTINUE_EXECUTION;
	}

	if (record.ExceptionCode == EXCEPTION_SINGLE_STEP && isWatchedThread && s_state->openPageCount > 0)
	{
		for (Int i = 0; i < s_state->openPageCount; ++i)
			::VirtualProtect(reinterpret_cast<void *>(s_state->openPages[i]), PAGE_SIZE_BYTES, PAGE_READONLY, &oldProtection);
		s_state->openPageCount = 0;
		info->ContextRecord->EFlags &= ~TRAP_FLAG;
		return EXCEPTION_CONTINUE_EXECUTION;
	}

	return EXCEPTION_CONTINUE_SEARCH;
}

void addRegion(UnsignedInt begin, UnsignedInt end, DWORD protection)
{
	// Windows counts how often it uses the exception handler. The counter is on the heap too, directly in the description of
	// the handler or in a block that its third member points to. Protecting it would raise exceptions without an end.
	const UnsignedInt *handler = static_cast<const UnsignedInt *>(s_handler);
	const UnsignedInt excluded[] = { reinterpret_cast<UnsignedInt>(handler), handler[2] };
	for (Int i = 0; i < ARRAY_SIZE(excluded); ++i)
	{
		const UnsignedInt page = excluded[i] & ~(PAGE_SIZE_BYTES - 1);
		if (page >= begin && page < end)
		{
			addRegion(begin, page, protection);
			addRegion(page + PAGE_SIZE_BYTES, end, protection);
			return;
		}
	}

	if (begin < end)
	{
		const Region region = { begin, end, protection };
		s_regions.push_back(region);
	}
}

// Adds the writable memory between the addresses.
void addRegions(UnsignedInt begin, UnsignedInt end)
{
	while (begin < end)
	{
		MEMORY_BASIC_INFORMATION info;
		if (::VirtualQuery(reinterpret_cast<const void *>(begin), &info, sizeof(info)) == 0)
			return;

		const UnsignedInt regionEnd = std::min<UnsignedInt>(end, reinterpret_cast<UnsignedInt>(info.BaseAddress) + info.RegionSize);
		if (info.State == MEM_COMMIT && (info.Protect == PAGE_READWRITE || info.Protect == PAGE_WRITECOPY))
			addRegion(begin, regionEnd, info.Protect);
		begin = regionEnd;
	}
}

// Free memory counts as an allocation of its own.
UnsignedInt getAllocationEnd(UnsignedInt address, MEMORY_BASIC_INFORMATION first)
{
	UnsignedInt end = address;
	MEMORY_BASIC_INFORMATION info = first;
	do
	{
		end = reinterpret_cast<UnsignedInt>(info.BaseAddress) + info.RegionSize;
	}
	while (first.State != MEM_FREE && ::VirtualQuery(reinterpret_cast<const void *>(end), &info, sizeof(info)) != 0
		&& info.State != MEM_FREE && info.AllocationBase == first.AllocationBase);
	return end;
}

// Stacks and the memory that Windows uses for the process and its threads must stay writable.
Bool isHeap(UnsignedInt begin, UnsignedInt end)
{
	MEMORY_BASIC_INFORMATION info;
	if (::VirtualQuery(reinterpret_cast<const void *>(begin), &info, sizeof(info)) == 0 || info.State != MEM_COMMIT || info.Protect != PAGE_READWRITE)
		return FALSE;

	const UnsignedInt SEGMENT_SIGNATURE = 0xFFEEFFEE;
	if (reinterpret_cast<const UnsignedInt *>(begin)[2] == SEGMENT_SIGNATURE)
		return TRUE;

	// Blocks from about half a megabyte have an allocation of their own.
	const UnsignedInt MIN_BLOCK_SIZE = 0x7F000;
	const UnsignedInt excluded[] = { reinterpret_cast<UnsignedInt>(s_state), reinterpret_cast<UnsignedInt>(NtCurrentTeb()) };
	for (Int i = 0; i < ARRAY_SIZE(excluded); ++i)
	{
		if (excluded[i] >= begin && excluded[i] < end)
			return FALSE;
	}
	return end - begin >= MIN_BLOCK_SIZE && info.RegionSize == end - begin;
}

void findRegions()
{
	s_regions.clear();

	// The variables of the program.
	const UnsignedInt imageBase = reinterpret_cast<UnsignedInt>(::GetModuleHandle(nullptr));
	const IMAGE_DOS_HEADER *dosHeader = reinterpret_cast<const IMAGE_DOS_HEADER *>(imageBase);
	const IMAGE_NT_HEADERS *headers = reinterpret_cast<const IMAGE_NT_HEADERS *>(imageBase + dosHeader->e_lfanew);
	s_state->imageBase = imageBase;
	s_state->codeBegin = imageBase + headers->OptionalHeader.BaseOfCode;
	s_state->codeEnd = s_state->codeBegin + headers->OptionalHeader.SizeOfCode;
	addRegions(imageBase, imageBase + headers->OptionalHeader.SizeOfImage);

	// The heap. All memory pools are in it.
	UnsignedInt address = 0x10000;
	MEMORY_BASIC_INFORMATION info;
	while (::VirtualQuery(reinterpret_cast<const void *>(address), &info, sizeof(info)) != 0)
	{
		const UnsignedInt end = getAllocationEnd(address, info);
		if (info.Type == MEM_PRIVATE && isHeap(address, end))
			addRegions(address, end);
		if (end <= address)
			return;
		address = end;
	}
}

} // namespace

Bool WriteDetector::start()
{
	if (s_state == nullptr)
	{
		s_state = static_cast<State *>(::VirtualAlloc(nullptr, sizeof(State), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
		if (s_state == nullptr)
			return FALSE;
		s_handler = ::AddVectoredExceptionHandler(1, onException);
	}

	findRegions();
	s_state->openPageCount = 0;
	s_state->writerCount = 0;
	s_state->threadId = ::GetCurrentThreadId();
	s_state->isActive = TRUE;

	for (size_t i = 0; i < s_regions.size(); ++i)
	{
		DWORD oldProtection;
		::VirtualProtect(reinterpret_cast<void *>(s_regions[i].begin), s_regions[i].end - s_regions[i].begin, PAGE_READONLY, &oldProtection);
	}
	return TRUE;
}

void WriteDetector::stop()
{
	for (size_t i = 0; i < s_regions.size(); ++i)
	{
		DWORD oldProtection;
		::VirtualProtect(reinterpret_cast<void *>(s_regions[i].begin), s_regions[i].end - s_regions[i].begin, s_regions[i].protection, &oldProtection);
	}
	s_state->isActive = FALSE;
}

Int WriteDetector::getWriterCount()
{
	return s_state ? s_state->writerCount : 0;
}

const WriteDetector::Writer &WriteDetector::getWriter(Int index)
{
	return s_state->writers[index];
}

#else

Bool WriteDetector::start()
{
	return FALSE;
}

void WriteDetector::stop()
{
}

Int WriteDetector::getWriterCount()
{
	return 0;
}

const WriteDetector::Writer &WriteDetector::getWriter(Int)
{
	static const Writer writer = { 0 };
	return writer;
}

#endif
