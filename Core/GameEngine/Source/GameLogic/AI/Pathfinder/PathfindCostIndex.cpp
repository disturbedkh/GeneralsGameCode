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
#include "GameLogic/Pathfinder/PathfindCostIndex.h"

#if defined(_MSC_VER) && _MSC_VER >= 1300
#include <intrin.h>
#endif

static inline UnsignedInt highestBit(UnsignedInt value)
{
#if defined(_MSC_VER) && _MSC_VER >= 1300
	unsigned long index;
	_BitScanReverse(&index, value);
	return index;
#elif defined(__GNUC__)
	return 31 - __builtin_clz(value);
#else
	UnsignedInt index = 0;
	if (value & 0xFFFF0000) { value >>= 16; index += 16; }
	if (value & 0x0000FF00) { value >>= 8; index += 8; }
	if (value & 0x000000F0) { value >>= 4; index += 4; }
	if (value & 0x0000000C) { value >>= 2; index += 2; }
	if (value & 0x00000002) { index += 1; }
	return index;
#endif
}

static inline UnsignedInt bitsBelow(UnsignedInt index)
{
	return (1u << (index & 31)) - 1;
}

PathfindCostIndex::PathfindCostIndex()
	: m_searchNumber(0)
	, m_count(0)
	, m_markCount(0)
	, m_isValid(false)
	, m_useFixedPathfinding(false)
{
	memset(m_top, 0, sizeof(m_top));
	memset(m_groups, 0, sizeof(m_groups));
	memset(m_words, 0, sizeof(m_words));
}

void PathfindCostIndex::reset(Bool useFixedPathfinding)
{
	for (UnsignedInt top = 0; top < TOP_COUNT; ++top)
	{
		while (m_top[top] != 0)
		{
			const UnsignedInt group = top * 32 + highestBit(m_top[top]);
			while (m_groups[group] != 0)
			{
				const UnsignedInt bit = highestBit(m_groups[group]);
				m_words[group * 32 + bit] = 0;
				m_groups[group] &= ~(1u << bit);
			}
			m_top[top] &= ~(1u << (group & 31));
		}
	}

	// 0 is the number of cells that do not belong to a search.
	if (++m_searchNumber == 0)
		++m_searchNumber;

	m_count = 0;
	m_isValid = true;
	m_useFixedPathfinding = (useFixedPathfinding != 0);
}

PathfindCellInfo *PathfindCostIndex::findLast(UnsignedInt totalCost) const
{
	const UnsignedInt word = totalCost >> 5;
	const UnsignedInt bits = m_words[word] & (bitsBelow(totalCost) | (1u << (totalCost & 31)));
	if (bits != 0)
		return m_last[word * 32 + highestBit(bits)];

	const UnsignedInt group = word >> 5;
	const UnsignedInt words = m_groups[group] & bitsBelow(word);
	if (words != 0)
	{
		const UnsignedInt lower = group * 32 + highestBit(words);
		return m_last[lower * 32 + highestBit(m_words[lower])];
	}

	UnsignedInt top = group >> 5;
	UnsignedInt groups = m_top[top] & bitsBelow(group);
	while (groups == 0)
	{
		if (top == 0)
			return nullptr;
		groups = m_top[--top];
	}

	const UnsignedInt lowerGroup = top * 32 + highestBit(groups);
	const UnsignedInt lower = lowerGroup * 32 + highestBit(m_groups[lowerGroup]);
	return m_last[lower * 32 + highestBit(m_words[lower])];
}

void PathfindCostIndex::setLast(UnsignedInt totalCost, PathfindCellInfo *info)
{
	m_last[totalCost] = info;
	m_words[totalCost >> 5] |= 1u << (totalCost & 31);
	m_groups[totalCost >> 10] |= 1u << ((totalCost >> 5) & 31);
	m_top[totalCost >> 15] |= 1u << ((totalCost >> 10) & 31);
}

void PathfindCostIndex::clearLast(UnsignedInt totalCost)
{
	if ((m_words[totalCost >> 5] &= ~(1u << (totalCost & 31))) != 0)
		return;
	if ((m_groups[totalCost >> 10] &= ~(1u << ((totalCost >> 5) & 31))) != 0)
		return;
	m_top[totalCost >> 15] &= ~(1u << ((totalCost >> 10) & 31));
}
