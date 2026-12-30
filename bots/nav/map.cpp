/*
 * Nostalgia: bots for ET: Legacy
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation, version 3. It comes with NO WARRANTY; see COPYING.txt.
 */
/**
 * @file map.cpp
 * @brief Reads the solids and the entities of a map file. Every number in the file is checked before it is used.
 */
#include "map.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace nav
{
namespace
{
enum
{
	LUMP_ENTITIES, LUMP_SHADERS, LUMP_PLANES, LUMP_MODELS = 7, LUMP_BRUSHES, LUMP_BRUSHSIDES, LUMP_DRAWVERTS,
	LUMP_SURFACES = 13, LUMPS = 17
};
const int VERSION         = 47;
const int SOLID_TO_PLAYER = 0x1 | 0x10000; // CONTENTS_SOLID, CONTENTS_PLAYERCLIP
const int WATER           = 0x20;          // CONTENTS_WATER
const int LADDER          = 0x8;           // SURF_LADDER
const int NONSOLID        = 0x4000;        // SURF_NONSOLID: a curve to walk through
const int PATCH           = 2;             // MST_PATCH
const int CURVE_STEPS     = 4;             // straight pieces for each curve of a patch
const float SHEET         = 1.f;           // a curve has no inside: how thick it counts, to each side

struct Shader { char name[64]; int32_t surface, contents; };
struct FilePlane { float n[3], d; };
struct Model { float mins[3], maxs[3]; int32_t firstSurface, surfaces, firstBrush, brushes; };
struct Brush { int32_t firstSide, sides, shader; };
struct Side { int32_t plane, shader; };
struct Vert { float xyz[3], st[2], lightmap[2], normal[3]; unsigned char color[4]; };
struct Surface
{
	int32_t shader, fog, type, firstVert, verts, firstIndex, indexes, lightmap[5];
	float lightmapVecs[12];
	int32_t width, height;
};

template<class T> struct Lump
{
	const char *at = nullptr;
	int count      = 0;
	T operator[](int i) const
	{
		T t;
		memcpy(&t, at + (size_t)i * sizeof(T), sizeof(T));
		return t;
	}
	bool holds(int first, int n) const { return first >= 0 && n >= 0 && first <= count && n <= count - first; }
};

template<class T> bool open(const char *file, size_t size, int lump, Lump<T> &out)
{
	int32_t place[2];
	memcpy(place, file + 8 + 8 * lump, 8);
	if (place[0] < 0 || place[1] < 0 || (size_t)place[0] > size || (size_t)place[1] > size - (size_t)place[0])
	{
		return false;
	}
	out.at    = file + place[0];
	out.count = place[1] / (int)sizeof(T);
	return true;
}

Vec operator-(Vec a, Vec b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
Vec operator+(Vec a, Vec b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
Vec operator*(Vec a, float f) { return { a.x * f, a.y * f, a.z * f }; }
float dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec cross(Vec a, Vec b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }

bool normalize(Vec &v)
{
	const float l = std::sqrt(dot(v, v));
	if (l < 1e-4f)
	{
		return false;
	}
	v = v * (1 / l);
	return true;
}

void grow(Vec &mins, Vec &maxs, Vec p)
{
	mins = { std::fmin(mins.x, p.x), std::fmin(mins.y, p.y), std::fmin(mins.z, p.z) };
	maxs = { std::fmax(maxs.x, p.x), std::fmax(maxs.y, p.y), std::fmax(maxs.z, p.z) };
}

/// The six sides of the box around a solid. The game widens solids by the player's box side by side, and these keep
/// sharp corners from growing too long.
void addBox(Solid &s)
{
	s.planes.push_back({ { 1, 0, 0 }, s.maxs.x });
	s.planes.push_back({ { -1, 0, 0 }, -s.mins.x });
	s.planes.push_back({ { 0, 1, 0 }, s.maxs.y });
	s.planes.push_back({ { 0, -1, 0 }, -s.mins.y });
	s.planes.push_back({ { 0, 0, 1 }, s.maxs.z });
	s.planes.push_back({ { 0, 0, -1 }, -s.mins.z });
}

void addTriangle(std::vector<Solid> &out, Vec a, Vec b, Vec c, int model)
{
	Vec n = cross(b - a, c - a);
	if (!normalize(n))
	{
		return;
	}
	Solid s;
	s.model  = model;
	s.ladder = false;
	s.water  = false;
	s.mins   = s.maxs = a;
	const Vec corner[3] = { a, b, c };
	for (Vec p : corner)
	{
		grow(s.mins, s.maxs, p + n * SHEET);
		grow(s.mins, s.maxs, p - n * SHEET);
	}
	s.planes.push_back({ n, dot(n, a) + SHEET });
	s.planes.push_back({ n * -1, -dot(n, a) + SHEET });
	for (int i = 0; i < 3; i++)
	{
		Vec side = cross(corner[(i + 1) % 3] - corner[i], n);
		if (normalize(side))
		{
			s.planes.push_back({ side, dot(side, corner[i]) });
		}
	}
	addBox(s);
	out.push_back(s);
}

/// A patch is a grid of curves, each held by three by three points.
void addPatch(std::vector<Solid> &out, const Surface &surface, const Lump<Vert> &verts, int model)
{
	const auto point = [&](int x, int y) {
		const Vert v = verts[surface.firstVert + y * surface.width + x];
		return Vec{ v.xyz[0], v.xyz[1], v.xyz[2] };
	};
	const auto bend = [](Vec a, Vec b, Vec c, float t) {
		return a * ((1 - t) * (1 - t)) + b * (2 * t * (1 - t)) + c * (t * t);
	};
	for (int px = 0; px + 2 < surface.width; px += 2)
	{
		for (int py = 0; py + 2 < surface.height; py += 2)
		{
			Vec grid[CURVE_STEPS + 1][CURVE_STEPS + 1];
			for (int i = 0; i <= CURVE_STEPS; i++)
			{
				Vec row[3];
				for (int k = 0; k < 3; k++)
				{
					row[k] = bend(point(px, py + k), point(px + 1, py + k), point(px + 2, py + k), i / (float)CURVE_STEPS);
				}
				for (int j = 0; j <= CURVE_STEPS; j++)
				{
					grid[i][j] = bend(row[0], row[1], row[2], j / (float)CURVE_STEPS);
				}
			}
			for (int i = 0; i < CURVE_STEPS; i++)
			{
				for (int j = 0; j < CURVE_STEPS; j++)
				{
					addTriangle(out, grid[i][j], grid[i + 1][j], grid[i + 1][j + 1], model);
					addTriangle(out, grid[i][j], grid[i + 1][j + 1], grid[i][j + 1], model);
				}
			}
		}
	}
}

void readEntities(const char *text, size_t size, std::vector<Entity> &out)
{
	Entity entity;
	std::string key;
	bool haveKey = false;
	for (size_t i = 0; i < size && text[i]; i++)
	{
		if (text[i] == '{')
		{
			entity.keys.clear();
			haveKey = false;
		}
		else if (text[i] == '}')
		{
			out.push_back(entity);
		}
		else if (text[i] == '"')
		{
			std::string word;
			for (i++; i < size && text[i] && text[i] != '"'; i++)
			{
				word += text[i];
			}
			if (haveKey)
			{
				entity.keys.push_back(std::make_pair(key, word));
			}
			else
			{
				key = word;
			}
			haveKey = !haveKey;
		}
	}
}
} // namespace

const char *Entity::get(const char *key, const char *otherwise) const
{
	for (const auto &pair : keys)
	{
		if (pair.first == key)
		{
			return pair.second.c_str();
		}
	}
	return otherwise;
}

bool Entity::vec(const char *key, Vec &out) const
{
	return sscanf(get(key), "%f %f %f", &out.x, &out.y, &out.z) == 3;
}

bool Map::read(const void *data, size_t size)
{
	const char *file = (const char *)data;
	int32_t version  = 0;
	if (size < 8 + 8 * LUMPS || memcmp(file, "IBSP", 4) != 0 || (memcpy(&version, file + 4, 4), version != VERSION))
	{
		error = "not a map of this game";
		return false;
	}
	Lump<char> text;
	Lump<Shader> shaders;
	Lump<FilePlane> planes;
	Lump<Model> modelList;
	Lump<Brush> brushes;
	Lump<Side> sides;
	Lump<Vert> verts;
	Lump<Surface> surfaces;
	if (!open(file, size, LUMP_ENTITIES, text) || !open(file, size, LUMP_SHADERS, shaders) || !open(file, size, LUMP_PLANES, planes)
	    || !open(file, size, LUMP_MODELS, modelList) || !open(file, size, LUMP_BRUSHES, brushes) || !open(file, size, LUMP_BRUSHSIDES, sides)
	    || !open(file, size, LUMP_DRAWVERTS, verts) || !open(file, size, LUMP_SURFACES, surfaces) || modelList.count < 1)
	{
		error = "the map file is damaged";
		return false;
	}
	readEntities(text.at, (size_t)text.count, entities);
	models = modelList.count;
	for (int m = 0; m < models; m++)
	{
		const Model model = modelList[m];
		if (!brushes.holds(model.firstBrush, model.brushes) || !surfaces.holds(model.firstSurface, model.surfaces))
		{
			error = "the map file is damaged";
			return false;
		}
		if (m == 0)
		{
			mins = { model.mins[0], model.mins[1], model.mins[2] };
			maxs = { model.maxs[0], model.maxs[1], model.maxs[2] };
		}
		for (int b = model.firstBrush; b < model.firstBrush + model.brushes; b++)
		{
			const Brush brush = brushes[b];
			// The first six sides of a brush are always those of the box around it.
			if (brush.sides < 6 || !sides.holds(brush.firstSide, brush.sides) || !shaders.holds(brush.shader, 1)
			    || !(shaders[brush.shader].contents & (SOLID_TO_PLAYER | WATER)))
			{
				continue;
			}
			Solid s;
			s.water  = !(shaders[brush.shader].contents & SOLID_TO_PLAYER);
			s.model  = m;
			s.ladder = false;
			float box[6];
			for (int i = 0; i < brush.sides; i++)
			{
				const Side side = sides[brush.firstSide + i];
				if (!planes.holds(side.plane, 1))
				{
					error = "the map file is damaged";
					return false;
				}
				const FilePlane p = planes[side.plane];
				s.planes.push_back({ { p.n[0], p.n[1], p.n[2] }, p.d });
				s.ladder |= shaders.holds(side.shader, 1) && (shaders[side.shader].surface & LADDER);
				if (i < 6)
				{
					box[i] = p.d;
				}
			}
			s.mins = { -box[0], -box[2], -box[4] };
			s.maxs = { box[1], box[3], box[5] };
			solids.push_back(s);
		}
		for (int i = model.firstSurface; i < model.firstSurface + model.surfaces; i++)
		{
			const Surface surface = surfaces[i];
			if (surface.type != PATCH || !shaders.holds(surface.shader, 1) || !(shaders[surface.shader].contents & SOLID_TO_PLAYER)
			    || (shaders[surface.shader].surface & NONSOLID))
			{
				continue;
			}
			if (surface.width < 3 || surface.height < 3 || surface.width > 129 || surface.height > 129
			    || !verts.holds(surface.firstVert, surface.width * surface.height))
			{
				error = "the map file is damaged";
				return false;
			}
			addPatch(solids, surface, verts, m);
		}
	}
	return true;
}
} // namespace nav
