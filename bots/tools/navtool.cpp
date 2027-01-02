/*
 * Nostalgia: bots for ET: Legacy
 * Copyright (C) 2026 Tautvydas Derzinskas
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation, version 3. It comes with NO WARRANTY; see COPYING.txt.
 */
/**
 * @file navtool.cpp
 * @brief Works out a map's navigation mesh without the game, and checks it.
 *
 * navtool map.bsp                        size, time, and whether every starting place is joined to the rest
 * navtool map.bsp out.bmp x y z x y z    also the way from one place to another (feet), and a picture of it all
 * ... x y z radius dear                  and with places to avoid, as in a plan for a map (bots/plans)
 */
#include "../nav/mesh.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <thread>

namespace
{
double now()
{
	return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

/// The polygons that can be reached from one.
std::set<dtPolyRef> reach(const dtNavMesh &mesh, dtPolyRef from)
{
	std::set<dtPolyRef> seen{ from };
	std::vector<dtPolyRef> next{ from };
	while (!next.empty())
	{
		const dtMeshTile *tile;
		const dtPoly *poly;
		const dtPolyRef ref = next.back();
		next.pop_back();
		mesh.getTileAndPolyByRefUnsafe(ref, &tile, &poly);
		for (unsigned int i = poly->firstLink; i != DT_NULL_LINK; i = tile->links[i].next)
		{
			if (tile->links[i].ref && seen.insert(tile->links[i].ref).second)
			{
				next.push_back(tile->links[i].ref);
			}
		}
	}
	return seen;
}

/// The floor at a place, or the first one below it: some starting places hang in the air.
dtPolyRef polyAt(const nav_t &nav, const float at[3])
{
	float p[3], found[3];
	const float room[3] = { 40, 72, 40 };
	dtQueryFilter filter;
	dtPolyRef ref = 0;
	nav::toRecast(at, p);
	for (int i = 0; i < 6 && !ref; i++, p[1] -= 72)
	{
		nav.query->findNearestPoly(p, room, &filter, &ref, found);
	}
	return ref;
}

struct Picture
{
	int w, h;
	float x0, y1, scale;
	std::vector<uint8_t> rgb;
	Picture(const nav::Map &map, float unitsPerPixel)
		: w((int)((map.maxs.x - map.mins.x) / unitsPerPixel) + 1), h((int)((map.maxs.y - map.mins.y) / unitsPerPixel) + 1), x0(map.mins.x), y1(map.maxs.y),
		scale(1 / unitsPerPixel), rgb((size_t)w * h * 3, 24)
	{
	}
	void dot(float x, float y, int r, int g, int b, int size)
	{
		const int px = (int)((x - x0) * scale), py = (int)((y1 - y) * scale);
		for (int i = std::max(0, py - size); i <= std::min(h - 1, py + size); i++)
		{
			for (int j = std::max(0, px - size); j <= std::min(w - 1, px + size); j++)
			{
				uint8_t *p = &rgb[((size_t)i * w + j) * 3];
				p[0] = (uint8_t)b, p[1] = (uint8_t)g, p[2] = (uint8_t)r;
			}
		}
	}
	void line(const float *a, const float *b, int r, int g, int bl, int size)
	{
		const int n = (int)(std::hypot(b[0] - a[0], b[1] - a[1]) * scale) + 1;
		for (int i = 0; i <= n; i++)
		{
			dot(a[0] + (b[0] - a[0]) * i / n, a[1] + (b[1] - a[1]) * i / n, r, g, bl, size);
		}
	}
	void triangle(const float *a, const float *b, const float *c, int r, int g, int bl)
	{
		const auto px = [&](const float *v) { return (v[0] - x0) * scale; };
		const auto py = [&](const float *v) { return (y1 - v[1]) * scale; };
		const float ax = px(a), ay = py(a), bx = px(b), by = py(b), cx = px(c), cy = py(c), area = (bx - ax) * (cy - ay) - (cx - ax) * (by - ay);
		if (std::fabs(area) < 1e-6f)
		{
			return;
		}
		for (int y = std::max(0, (int)std::min({ ay, by, cy })); y <= std::min(h - 1, (int)std::max({ ay, by, cy }) + 1); y++)
		{
			for (int x = std::max(0, (int)std::min({ ax, bx, cx })); x <= std::min(w - 1, (int)std::max({ ax, bx, cx }) + 1); x++)
			{
				const float u = ((bx - x) * (cy - y) - (cx - x) * (by - y)) / area, v = ((cx - x) * (ay - y) - (ax - x) * (cy - y)) / area;
				if (u >= 0 && v >= 0 && u + v <= 1)
				{
					uint8_t *p = &rgb[((size_t)y * w + x) * 3];
					p[0] = (uint8_t)bl, p[1] = (uint8_t)g, p[2] = (uint8_t)r;
				}
			}
		}
	}
	bool save(const char *file) const
	{
		const int row = (w * 3 + 3) & ~3;
		uint8_t head[54] = { 'B', 'M' };
		const auto put = [&](int at, uint32_t v) { memcpy(head + at, &v, 4); };
		put(2, 54 + row * h), put(10, 54), put(14, 40), put(18, w), put(22, h), put(26, 1 | 24 << 16);
		FILE *f = fopen(file, "wb");
		if (!f)
		{
			return false;
		}
		fwrite(head, 1, 54, f);
		std::vector<uint8_t> line(row, 0);
		for (int y = h - 1; y >= 0; y--)
		{
			memcpy(line.data(), &rgb[(size_t)y * w * 3], (size_t)w * 3);
			fwrite(line.data(), 1, row, f);
		}
		return fclose(f) == 0;
	}
};

struct Floor
{
	float height;
	const dtMeshTile *tile;
	const dtPoly *poly;
};
} // namespace

int main(int argc, char **argv)
{
	if (argc != 2 && (argc < 9 || (argc - 9) % 5))
	{
		fprintf(stderr, "navtool map.bsp [out.bmp x y z x y z [x y z radius dear]...]\n");
		return 2;
	}
	FILE *f = fopen(argv[1], "rb");
	if (!f)
	{
		perror(argv[1]);
		return 1;
	}
	std::vector<char> bsp;
	char part[65536];
	for (size_t n; (n = fread(part, 1, sizeof(part), f)) > 0;)
	{
		bsp.insert(bsp.end(), part, part + n);
	}
	fclose(f);
	char why[128] = "";
	double start = now();
	nav_t *nav = Nav_Create(bsp.data(), bsp.size(), why, sizeof(why));
	if (!nav)
	{
		fprintf(stderr, "%s\n", why);
		return 1;
	}
	printf("read in %.0f ms: %zu solids, %zu entities, %d parts\n", now() - start, nav->map.solids.size(), nav->map.entities.size(), nav->map.models - 1);
	start = now();
	Nav_Start(nav);
	while (Nav_Work(nav, 64))
	{
		std::this_thread::sleep_for(std::chrono::milliseconds(2));
	}
	const dtNavMesh &mesh = *nav->mesh;
	int polys = 0, bytes = 0, links[nav::AREAS] = {}, loose = 0;
	for (int i = 0; i < mesh.getMaxTiles(); i++)
	{
		if (const dtMeshHeader *h = mesh.getTile(i)->header)
		{
			polys += h->polyCount - h->offMeshConCount;
			bytes += mesh.getTile(i)->dataSize;
			for (int j = h->offMeshBase; j < h->polyCount; j++)
			{
				const dtPoly &p = mesh.getTile(i)->polys[j];
				int ends        = 0; // one link leads out of it; the way in belongs to the floor it starts from
				for (unsigned int k = p.firstLink; k != DT_NULL_LINK; k = mesh.getTile(i)->links[k].next)
				{
					ends++;
				}
				ends >= 2 ? links[p.getArea()]++ : loose++;
			}
		}
	}
	printf("mesh in %.0f ms: %d squares, %d polygons, %d KB\n", now() - start, nav->across * nav->along, polys, bytes / 1024);
	printf("ways: %d drops, %d that hurt, %d jumps, %d ladders; %d lead nowhere\n", links[nav::AREA_DROP], links[nav::AREA_FALL], links[nav::AREA_JUMP], links[nav::AREA_LADDER], loose);
	{
		// What is saved must load again, and give the same squares without any work.
		size_t size = 0;
		void *saved = Nav_Save(nav, &size);
		nav_t *again = Nav_Create(bsp.data(), bsp.size(), why, sizeof(why));
		start = now();
		const bool good = Nav_Load(again, saved, size) && Nav_Work(again, 1 << 30) == 0 && Nav_Ready(again) && !Nav_Unsaved(again);
		((char *)saved)[size / 2] ^= 1;
		nav_t *third = Nav_Create(bsp.data(), bsp.size(), why, sizeof(why));
		const bool refused = !Nav_Load(third, saved, size);
		printf("saved: %zu KB, loaded in %.0f ms%s%s\n", size / 1024, now() - start, good ? "" : ", BUT NOT WHOLE", refused ? "" : ", A DAMAGED FILE WAS TAKEN");
		free(saved);
		Nav_Free(again);
		Nav_Free(third);
	}

	// From every starting place one has to get to the largest part of the map.
	struct Start
	{
		std::string team;
		nav::Vec at;
		dtPolyRef ref;
		size_t reached;
	};
	std::vector<Start> starts;
	std::map<dtPolyRef, size_t> known;
	size_t most = 0;
	int lost    = 0;
	for (const nav::Entity &e : nav->map.entities)
	{
		const std::string kind = e.get("classname");
		nav::Vec o;
		if ((kind != "team_CTF_redspawn" && kind != "team_CTF_bluespawn") || !e.vec("origin", o))
		{
			continue;
		}
		const float at[3]   = { o.x, o.y, o.z - 24 };
		const dtPolyRef ref = polyAt(*nav, at);
		if (ref && !known.count(ref))
		{
			known[ref] = reach(mesh, ref).size();
		}
		starts.push_back({ kind == "team_CTF_redspawn" ? "Axis" : "Allies", o, ref, ref ? known[ref] : 0 });
		most = std::max(most, starts.back().reached);
	}
	for (const Start &s : starts)
	{
		if (s.reached < most / 2)
		{
			lost++;
			printf("cut off: %s at %.0f %.0f %.0f, reaches %zu polygons\n", s.team.c_str(), s.at.x, s.at.y, s.at.z, s.reached);
		}
	}
	printf("starting places: %zu, cut off %d; the largest part has %zu polygons\n", starts.size(), lost, most);
	if (argc >= 9 && (argc - 9) % 5 == 0)
	{
		float a[3], b[3];
		for (int i = 0; i < 3; i++)
		{
			a[i] = (float)atof(argv[3 + i]);
			b[i] = (float)atof(argv[6 + i]);
		}
		static navCorner_t corners[1024];
		int whole = 0;
		start = now();
		std::vector<navShun_t> shuns;
		for (int i = 9; i < argc; i += 5)
		{
			navShun_t shun = {};
			for (int j = 0; j < 3; j++)
			{
				shun.at[j] = (float)atof(argv[i + j]);
			}
			shun.radius = (float)atof(argv[i + 3]);
			shun.dear   = (float)atof(argv[i + 4]);
			shuns.push_back(shun);
		}
		const navWalker_t who = { NAV_ALL, 0, 0, shuns.data(), (int)shuns.size() };
		float length = 0;
		const int n = Nav_Path(nav, a, b, &who, corners, 1024, &whole, &length);
		const double took = now() - start;
		printf("way: %d corners, %.0f units, %s, found in %.1f ms\n", n, length, !n ? "none" : whole ? "all the way" : "NOT all the way", took);
		for (int i = 0; i < n; i++)
		{
			const int how = corners[i].how;
			printf("  %.0f %.0f %.0f%s\n", corners[i].at[0], corners[i].at[1], corners[i].at[2], how & NAV_LADDER ? " ladder" : how & NAV_JUMP ? " jump" : how & NAV_DROP ? " drop" : how & NAV_CROUCH ? " crouch" : how & NAV_SWIM ? " swim" : how & NAV_WALK ? "" : " door");
		}
		const std::set<dtPolyRef> reached = reach(mesh, polyAt(*nav, a));
		std::vector<Floor> floors;
		for (int i = 0; i < mesh.getMaxTiles(); i++)
		{
			const dtMeshTile *tile = mesh.getTile(i);
			for (int j = 0; tile->header && j < tile->header->polyCount; j++)
			{
				const dtPoly *poly = &tile->polys[j];
				if (poly->getType() == DT_POLYTYPE_GROUND && reached.count(mesh.getPolyRefBase(tile) | (dtPolyRef)j)) // not the sky's roof
				{
					floors.push_back({ tile->verts[poly->verts[0] * 3 + 1], tile, poly });
				}
			}
		}
		std::sort(floors.begin(), floors.end(), [](const Floor &x, const Floor &y) { return x.height < y.height; });
		Picture picture(nav->map, 6);
		for (const Floor &fl : floors)
		{
			float v[DT_VERTS_PER_POLYGON][3];
			for (int i = 0; i < fl.poly->vertCount; i++)
			{
				nav::toGame(&fl.tile->verts[fl.poly->verts[i] * 3], v[i]);
			}
			const float t   = std::min(1.f, std::max(0.f, (fl.height + 700) / 900));
			const int light = 70 + (int)(150 * t);
			for (int i = 2; i < fl.poly->vertCount; i++)
			{
				picture.triangle(v[0], v[i - 1], v[i], light / 3, light, light / 2);
			}
		}
		for (int i = 0; i < mesh.getMaxTiles(); i++)
		{
			const dtMeshTile *tile = mesh.getTile(i);
			for (int j = 0; tile->header && j < tile->header->offMeshConCount; j++)
			{
				float u[3], v[3];
				nav::toGame(tile->offMeshCons[j].pos, u);
				nav::toGame(tile->offMeshCons[j].pos + 3, v);
				const int area = tile->polys[tile->offMeshCons[j].poly].getArea();
				picture.line(u, v, area == nav::AREA_JUMP ? 240 : 60, area == nav::AREA_LADDER ? 240 : 90, area == nav::AREA_JUMP ? 60 : 240, 0);
			}
		}
		for (int i = 1; i < n; i++)
		{
			picture.line(corners[i - 1].at, corners[i].at, 255, 230, 60, 2);
		}
		picture.dot(a[0], a[1], 80, 160, 255, 8);
		picture.dot(b[0], b[1], 255, 60, 60, 8);
		if (!picture.save(argv[2]))
		{
			perror(argv[2]);
			return 1;
		}
	}
	Nav_Free(nav);
	return lost ? 1 : 0;
}
