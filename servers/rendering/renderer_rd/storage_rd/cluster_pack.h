/**************************************************************************/
/*  cluster_pack.h                                                        */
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

#include "core/templates/vector.h"

// A mesh's clusters (MeshStorage, docs/ideas/gpu-driven-plants.md) in one small buffer, the same rows and groups for both
// renderers (docs/ideas/shared-cluster-indices.md, "The table"). Forward+ (multimesh_cull.glsl) draws the mesh's plain
// indices, so its rows name a range of those and there is no data (encode_rows()). Mobile (cluster_compact.glsl) copies the
// triangles in a compute pass, so its rows name packed ones (encode(); docs/ideas/mobile-cluster-culling.md, "Memory").
// In 32-bit words:
//   header   cluster count, first word of the groups, group count, total words
//   rows     ROW_WORDS a cluster: bounding sphere, cone (axis and cutoff, 8 bits each), first word of its data, counts,
//            its own group, the finer group it came from (NO_GROUP: original triangles), a word kept for how far its
//            vertices bend (0)
//   groups   GROUP_WORDS each: sphere and error, once for the clusters that share them
//   data     per cluster: its lowest vertex; per 32 corners how many vertices came before (8 bits each); a bit per
//            corner, set where a vertex is named for the first time; those vertices, as differences from the lowest of their
//            run; for the other corners, how many first-named vertices back theirs is; and the runs' lowests, from the
//            cluster's. Runs are vertices named one after another that lie near each other in the mesh, as a leaf's do.
//            Where a cluster has them, a bit per vertex sets where one starts, with the count before each 32 as above,
//            in front of the differences. All take as many bits each as the cluster needs.
// Counts word: triangles - 1 (7 bits), vertices - 1 (8), bits of a vertex (6), of a run's lowest (6, 0: no runs), of a
// reference back (4). In Forward+'s rows the first word of the data is the first index, and the counts word is triangles - 1
// (16 bits) and the longest triangle edge as a half float, rounded up (16).
// The first-named bits and references back are the reuse coding of Kuth et al., "Towards Practical Meshlet Compression"
// (2024), kept per corner rather than per strip triangle, so leaves of a few triangles need no strips.
struct ClusterPack {
	static constexpr uint32_t VERSION = 1; // Of the layout above: packs are kept on disk (mesh_storage_levels.cpp).
	static constexpr uint32_t HEADER_WORDS = 4;
	static constexpr uint32_t ROW_WORDS = 10;
	static constexpr uint32_t GROUP_WORDS = 5;
	static constexpr uint32_t DATA_HEADER_WORDS = 4;
	static constexpr uint32_t MAX_TRIANGLES = 128;
	static constexpr uint32_t MAX_VERTICES = 255;
	static constexpr uint32_t NO_GROUP = 0xFFFFFFFFu;

	// p_table: MeshStorage::CLUSTER_ROW_SIZE bytes a cluster; p_indices: in cluster order. Empty where a cluster is over
	// MAX_TRIANGLES or MAX_VERTICES. The triangles keep their corners' order, but not their own within a cluster.
	static Vector<uint8_t> encode(const Vector<uint8_t> &p_table, uint32_t p_count, const Vector<uint8_t> &p_indices, bool p_index_16);
	// The header, rows and groups alone, for clusters drawn from plain indices.
	static Vector<uint8_t> encode_rows(const Vector<uint8_t> &p_table, uint32_t p_count);
	// A cluster's vertices, three a triangle, as the shader reads them.
	static Vector<uint32_t> decode(const Vector<uint8_t> &p_pack, uint32_t p_cluster);
};
