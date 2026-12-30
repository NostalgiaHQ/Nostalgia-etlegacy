/*
 * Nostalgia: bots for ET: Legacy
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation, version 3. It comes with NO WARRANTY; see COPYING.txt.
 */
/**
 * @file store.cpp
 * @brief The squares in memory, and in a file: a header, then each square's key, place, size and data.
 */
#include "store.h"

#include <cstring>

namespace nav
{
namespace
{
const char NAME[8]    = { 'N', 'O', 'S', 'T', 'N', 'A', 'V', '1' };
const int MOST_ALIKE  = 6;        // of one square: a tank that stops anywhere would fill the store
const size_t LARGEST  = 1u << 24; // of a square

struct Head
{
	char name[8];
	uint64_t map, sum;
	uint32_t count, unused;
};
struct Item
{
	uint64_t key;
	int32_t square;
	uint32_t size;
};
} // namespace

uint64_t hash(const void *data, size_t size, uint64_t from)
{
	const unsigned char *p = (const unsigned char *)data;
	for (size_t i = 0; i < size; i++)
	{
		from = (from ^ p[i]) * 1099511628211ull;
	}
	return from;
}

const Blob *Store::find(uint64_t key) const
{
	const auto it = squares.find(key);
	return it == squares.end() ? nullptr : &it->second.data;
}

void Store::put(uint64_t key, int square, const Blob &data)
{
	std::vector<uint64_t> &alike = keys[square];
	if (squares.find(key) == squares.end())
	{
		if ((int)alike.size() >= MOST_ALIKE)
		{
			squares.erase(alike.front());
			alike.erase(alike.begin());
		}
		alike.push_back(key);
	}
	squares[key] = Entry{ square, data };
	changed      = true;
}

bool Store::read(const void *data, size_t size, uint64_t map)
{
	const char *at = (const char *)data;
	Head head;
	if (size < sizeof(head) || (memcpy(&head, at, sizeof(head)), memcmp(head.name, NAME, sizeof(NAME)) != 0) || head.map != map
	    || head.sum != hash(at + sizeof(head), size - sizeof(head)))
	{
		return false;
	}
	size -= sizeof(head);
	at   += sizeof(head);
	for (uint32_t i = 0; i < head.count; i++)
	{
		Item item;
		if (size < sizeof(item) || (memcpy(&item, at, sizeof(item)), item.size > LARGEST) || item.size > size - sizeof(item))
		{
			squares.clear();
			keys.clear();
			return false;
		}
		put(item.key, item.square, Blob((const unsigned char *)at + sizeof(item), (const unsigned char *)at + sizeof(item) + item.size));
		at               += sizeof(item) + item.size;
		size             -= sizeof(item) + item.size;
	}
	changed = false;
	return true;
}

Blob Store::write(uint64_t map)
{
	Head head;
	memset(&head, 0, sizeof(head));
	memcpy(head.name, NAME, sizeof(NAME));
	head.map   = map;
	head.count = (uint32_t)squares.size();
	Blob out(sizeof(head));
	for (const auto &pair : squares)
	{
		const Item item = { pair.first, pair.second.square, (uint32_t)pair.second.data.size() };
		out.insert(out.end(), (const unsigned char *)&item, (const unsigned char *)&item + sizeof(item));
		out.insert(out.end(), pair.second.data.begin(), pair.second.data.end());
	}
	head.sum = hash(out.data() + sizeof(head), out.size() - sizeof(head));
	memcpy(out.data(), &head, sizeof(head));
	changed = false;
	return out;
}
} // namespace nav
