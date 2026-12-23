/**************************************************************************/
/*  world_exclusion_3d.h                                                  */
/**************************************************************************/
/*                         This file is part of:                          */
/*                                BERLENGA                                */
/*                          https://berlenga.dev                          */
/**************************************************************************/
/* Copyright (c) 2026-present Paulo Canilho and Berlenga contributors.    */
/*                                                                        */
/* This Source Code Form is subject to the terms of the Mozilla Public    */
/* License, v. 2.0. If a copy of the MPL was not distributed with this    */
/* file, You can obtain one at https://mozilla.org/MPL/2.0/.              */
/*                                                                        */
/* Portions Copyright (c) 2014-present Godot Engine contributors (see     */
/* AUTHORS.md) and (c) 2007-2014 Juan Linietsky, Ariel Manzur, under the  */
/* MIT license in LICENSE.txt.                                            */
/**************************************************************************/

#pragma once

#include "core/templates/local_vector.h"
#include "scene/3d/path_3d.h"

// One keep-out area as plain data, copied for worker threads (docs/ideas/editor-tools.md, C).
struct WorldExclusionShape {
	enum Type {
		TYPE_BOX,
		TYPE_AREA, // a closed curve's polygon
		TYPE_TRACK, // an open curve's band of width
		TYPE_GRID, // a raster of kind bits (a WorldExclusionSource's: Landscape3D's run-time clearings)
	};
	uint32_t kinds = 0;
	Type type = TYPE_BOX;
	Transform2D to_local; // world (x, z) to the box's local frame (box)
	Vector2 half; // box half size, local
	Vector<Vector2> points; // polygon or polyline, world (x, z)
	real_t half_width = 0.0;
	real_t fade = 0.0;
	Rect2 bounds; // world (x, z), fade included
	ObjectID fill_target; // a WorldFill3D's field (else a keep-out)
	// TYPE_GRID: grid_size points of kind bits (WorldExclusion3D::Kind), point (i, j) at to_local's (i, j); a point keeps
	// out the reader whose kind (grid_kind, set when read) it holds. grid_cover: how far each point is covered (255 all,
	// 128 the edge), read between the points, so the edge runs smoothly through the cells; a point that holds no kind
	// counts under a half, one that does at least a half.
	Vector<uint8_t> grid;
	Vector<uint8_t> grid_cover;
	Vector2i grid_size;
	uint32_t grid_kind = 0;

	// 1 inside (past the fade), 0 outside.
	float keep_out(const Vector2 &p_xz) const;
};

// Keep-out areas that are not nodes (Landscape3D's run-time clearings, docs/ideas/landscape-runtime-edits.md): a source
// appends its current shapes of p_kind when a system reads the registry (main thread). A source announces its changes
// itself (WorldContracts.exclusions_changed).
class WorldExclusionSource {
public:
	virtual void exclusion_shapes(uint32_t p_kind, LocalVector<WorldExclusionShape> &r_shapes) const = 0;
	virtual ~WorldExclusionSource() {}
};

// The keep-out areas of a world, as one list for worker threads, and the fill areas (WorldFill3D) of the system that
// read them: a system named by fills grows only inside them.
struct WorldExclusions {
	LocalVector<WorldExclusionShape> shapes;
	LocalVector<WorldExclusionShape> fills;
	bool is_empty() const { return shapes.is_empty() && fills.is_empty(); }
	bool any_in(const Rect2 &p_rect) const;
	// The strongest keep-out at p_xz (0 none, 1 fully kept out); outside the reader's fills, if it has any, 1.
	float keep_out(const Vector2 &p_xz) const;
	// The current areas of p_kind (WorldExclusion3D::Kind bits) from the registry, for the system p_reader (its fills;
	// the others' fills keep it out where their kinds say). Main thread.
	void read(uint32_t p_kind, ObjectID p_reader = ObjectID());
};

// A keep-out area for the procedural systems (after Unreal PCG Biome Core's exclusion volumes and splines): plants,
// grass and stones are not placed inside it. The curve decides the shape: a closed curve of three or more points is
// an area, an open one a track of [member width]; with fewer than two points it is a box of [member size] round the
// node (its rotation about Y and scale apply). Edges fade over [member fade]. Systems read the areas through
// WorldContracts and place again only the ground an area covered before or after a change.
class WorldExclusion3D : public Path3D {
	GDCLASS(WorldExclusion3D, Path3D);

public:
	enum Kind {
		KIND_PLANTS = 1,
		KIND_GRASS = 2,
		KIND_ROCKS = 4,
	};

private:
	uint32_t kinds = KIND_PLANTS | KIND_GRASS | KIND_ROCKS;
	bool closed = true;
	Vector2 size = Vector2(16, 16);
	real_t width = 4.0;
	real_t fade = 1.0;
	Rect2 published; // the bounds last announced
	bool change_queued = false;

	static LocalVector<WorldExclusion3D *> registry;
	static LocalVector<WorldExclusionSource *> sources;

protected:
	void _changed();
	void _announce();
	void _curve_changed();

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	static void register_source(WorldExclusionSource *p_source);
	static void unregister_source(WorldExclusionSource *p_source);
	static void read_all(uint32_t p_kind, LocalVector<WorldExclusionShape> &r_shapes, ObjectID p_reader = ObjectID(), LocalVector<WorldExclusionShape> *r_fills = nullptr);
	virtual ObjectID get_fill_target() const { return ObjectID(); }

	WorldExclusionShape get_shape() const;
	float get_keep_out_at(const Vector3 &p_position) const;

	void set_kinds(uint32_t p_kinds);
	uint32_t get_kinds() const { return kinds; }
	void set_closed(bool p_closed);
	bool is_closed() const { return closed; }
	void set_size(const Vector2 &p_size);
	Vector2 get_size() const { return size; }
	void set_width(real_t p_width);
	real_t get_width() const { return width; }
	void set_fade(real_t p_fade);
	real_t get_fade() const { return fade; }

	PackedStringArray get_configuration_warnings() const override;

	WorldExclusion3D();
};

VARIANT_ENUM_CAST(WorldExclusion3D::Kind);

// The opposite of a keep-out (after Canvas of Kings' plots, docs/ideas/editor-tools.md G): the field it names
// (a VegetationField3D, GrassField3D or RockField3D) grows only inside the fills that name it, with its own species
// rules there, and the other systems in kinds are kept out of it. Shape, size, width and fade as WorldExclusion3D.
class WorldFill3D : public WorldExclusion3D {
	GDCLASS(WorldFill3D, WorldExclusion3D);

	NodePath field;
	ObjectID announced_target;

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	ObjectID get_fill_target() const override;

	void set_field(const NodePath &p_field);
	NodePath get_field() const { return field; }

	PackedStringArray get_configuration_warnings() const override;

	WorldFill3D();
};
