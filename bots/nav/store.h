/*
 * Nostalgia: bots for ET: Legacy
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation, version 3. It comes with NO WARRANTY; see COPYING.txt.
 */
/**
 * @file store.h
 * @brief Keeps every square of the mesh that was worked out, for the next round and for a wall that stands again. What
 * stands in a square is its key, so an old square is never taken for a new one.
 */
#ifndef BOTS_NAV_STORE_H
#define BOTS_NAV_STORE_H

#include <cstddef>
#include <cstdint>
#include <map>
#include <vector>

namespace nav
{
typedef std::vector<unsigned char> Blob;

/// A plain hash (FNV-1a), to tell maps and squares apart. Not a protection against anyone.
uint64_t hash(const void *data, size_t size, uint64_t from = 14695981039346656037ull);

class Store
{
public:
	const Blob *find(uint64_t key) const;
	void put(uint64_t key, int square, const Blob &data);
	/// Takes in what write() gave, when it is of the same map and not damaged.
	bool read(const void *data, size_t size, uint64_t map);
	Blob write(uint64_t map);
	size_t count() const { return squares.size(); }
	bool changed = false; ///< since it was read or written

private:
	struct Entry
	{
		int square;
		Blob data;
	};
	std::map<uint64_t, Entry> squares;
	std::map<int, std::vector<uint64_t> > keys; ///< of each square, the oldest first
};
} // namespace nav

#endif
