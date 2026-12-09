/**************************************************************************/
/*  godot_physx_cook_cache.cpp                                            */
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

#include "godot_physx_cook_cache.h"

#include "../godot_physx_conversions.h"

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/os/mutex.h"
#include "core/os/os.h"
#include "core/os/thread.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"

#include <PxPhysicsAPI.h>
#include <cooking/PxCooking.h>
#include <extensions/PxDefaultStreams.h>

using namespace physx;

namespace {

// Bumped when the cooking settings or the data layout below change: older files are then ignored.
constexpr uint32_t COOK_FORMAT = 1;
constexpr uint32_t FILE_MAGIC = 0x43585047; // "GPXC"

enum Kind : uint8_t {
	KIND_TRIANGLES = 1,
	KIND_CONVEX = 2,
};

struct Entry {
	PxBase *mesh = nullptr;
	uint64_t used_usec = 0;
};

struct Stats {
	uint64_t cooks = 0;
	uint64_t cook_usec = 0;
	uint64_t disk_loads = 0;
	uint64_t disk_usec = 0;
	uint64_t memory_hits = 0;
	uint64_t prepared = 0;
	uint64_t main_cooks = 0;
	uint64_t main_cook_usec = 0;
};

Mutex cache_mutex;
HashMap<uint64_t, Entry> entries;
Stats stats;
uint64_t last_purge_usec = 0;

bool gpu_data() {
#ifdef GODOT_PHYSX_GPU
	return true;
#else
	return false;
#endif
}

// 64 bits of the points, the kind and everything the cook reads besides them (two 32-bit murmur3 passes with
// different seeds). The point count goes in too.
uint64_t key_of(Kind p_kind, const Vector<Vector3> &p_points, bool p_backface) {
	const uint32_t settings = (uint32_t(p_kind) << 24) | (uint32_t(p_backface) << 16) | (uint32_t(gpu_data()) << 8) | COOK_FORMAT;
	const uint8_t *bytes = reinterpret_cast<const uint8_t *>(p_points.ptr());
	const int len = p_points.size() * (int)sizeof(Vector3);
	uint32_t lo = hash_murmur3_buffer(bytes, len, hash_murmur3_one_32(settings, 0x9E3779B9));
	uint32_t hi = hash_murmur3_buffer(bytes, len, hash_murmur3_one_32(uint32_t(p_points.size()), settings ^ 0x85EBCA6B));
	return (uint64_t(hi) << 32) | lo;
}

bool disk_cache_on() {
	return GLOBAL_GET_CACHED(bool, "physics/physx_3d/cooking/disk_cache");
}

String disk_path(uint64_t p_key) {
	return OS::get_singleton()->get_user_data_dir().path_join("physx_cooked").path_join(vformat("%016x.bin", p_key));
}

// The cooking settings, as GodotPhysXShape3D used them before this cache.
PxCookingParams cooking_params(PxPhysics *p_physics, Kind p_kind) {
	PxCookingParams params(p_physics->getTolerancesScale());
	if (p_kind == KIND_TRIANGLES) {
		params.meshWeldTolerance = 0.001f;
		params.meshPreprocessParams |= PxMeshPreprocessingFlag::eWELD_VERTICES;
	}
#ifdef GODOT_PHYSX_GPU
	params.buildGPUData = true; // required for GPU dynamics to collide against the mesh
#endif
	return params;
}

// Godot's faces (clockwise front) as PhysX triangles (counter-clockwise), with a flipped copy of each after the
// originals when back faces collide (GodotPhysXShape3D::source_face_index()).
void triangle_desc(const Vector<Vector3> &p_faces, bool p_backface, LocalVector<PxVec3> &r_verts, LocalVector<PxU32> &r_indices, PxTriangleMeshDesc &r_desc) {
	const int tri_count = p_faces.size() / 3;
	const int cooked = p_backface ? tri_count * 2 : tri_count;
	r_verts.resize(p_faces.size());
	r_indices.resize(cooked * 3);
	for (int i = 0; i < p_faces.size(); i++) {
		r_verts[i] = to_px(p_faces[i]);
	}
	for (int t = 0; t < tri_count; t++) {
		r_indices[t * 3 + 0] = t * 3 + 0;
		r_indices[t * 3 + 1] = t * 3 + 2;
		r_indices[t * 3 + 2] = t * 3 + 1;
	}
	for (int t = tri_count; t < cooked; t++) {
		const int s = t - tri_count;
		r_indices[t * 3 + 0] = s * 3 + 0;
		r_indices[t * 3 + 1] = s * 3 + 1;
		r_indices[t * 3 + 2] = s * 3 + 2;
	}
	r_desc.points.count = r_verts.size();
	r_desc.points.stride = sizeof(PxVec3);
	r_desc.points.data = r_verts.ptr();
	r_desc.triangles.count = cooked;
	r_desc.triangles.stride = 3 * sizeof(PxU32);
	r_desc.triangles.data = r_indices.ptr();
}

PxBase *load_from_disk(PxPhysics *p_physics, Kind p_kind, uint64_t p_key) {
	const String path = disk_path(p_key);
	if (!FileAccess::exists(path)) {
		return nullptr;
	}
	Ref<FileAccess> f = FileAccess::open(path, FileAccess::READ);
	if (f.is_null() || f->get_32() != FILE_MAGIC || f->get_32() != COOK_FORMAT || f->get_32() != PX_PHYSICS_VERSION || f->get_8() != p_kind) {
		return nullptr;
	}
	const uint64_t size = f->get_64();
	if (size == 0 || size > f->get_length()) {
		return nullptr;
	}
	Vector<uint8_t> bytes;
	bytes.resize(size);
	if (f->get_buffer(bytes.ptrw(), size) != size) {
		return nullptr;
	}
	PxDefaultMemoryInputData in(bytes.ptrw(), (PxU32)size);
	if (p_kind == KIND_TRIANGLES) {
		return p_physics->createTriangleMesh(in);
	}
	return p_physics->createConvexMesh(in);
}

void save_to_disk(Kind p_kind, uint64_t p_key, const PxDefaultMemoryOutputStream &p_stream) {
	const String path = disk_path(p_key);
	const String dir = path.get_base_dir();
	if (!DirAccess::exists(dir)) {
		DirAccess::make_dir_recursive_absolute(dir);
	}
	// Written under a name of its own, then moved into place: a reader never sees half a file.
	const String tmp = path + vformat(".%d.tmp", (int64_t)Thread::get_caller_id());
	{
		Ref<FileAccess> f = FileAccess::open(tmp, FileAccess::WRITE);
		if (f.is_null()) {
			return;
		}
		f->store_32(FILE_MAGIC);
		f->store_32(COOK_FORMAT);
		f->store_32(PX_PHYSICS_VERSION);
		f->store_8(p_kind);
		f->store_64(p_stream.getSize());
		f->store_buffer(p_stream.getData(), p_stream.getSize());
	}
	Ref<DirAccess> da = DirAccess::create(DirAccess::ACCESS_FILESYSTEM);
	if (da->rename(tmp, path) != OK) {
		da->remove(tmp);
	}
}

// Cooks (to a stream kept on disk when the disk cache is on, else straight into a mesh).
PxBase *cook(PxPhysics *p_physics, Kind p_kind, uint64_t p_key, const Vector<Vector3> &p_points, bool p_backface) {
	const PxCookingParams params = cooking_params(p_physics, p_kind);
	const bool disk = disk_cache_on();
	if (p_kind == KIND_TRIANGLES) {
		LocalVector<PxVec3> verts;
		LocalVector<PxU32> indices;
		PxTriangleMeshDesc desc;
		triangle_desc(p_points, p_backface, verts, indices, desc);
		PxTriangleMeshCookingResult::Enum result = PxTriangleMeshCookingResult::eSUCCESS;
		if (!disk) {
			PxTriangleMesh *m = PxCreateTriangleMesh(params, desc, *PxGetStandaloneInsertionCallback(), &result);
			ERR_FAIL_NULL_V_MSG(m, nullptr, vformat("PhysX: triangle mesh cooking failed (result %d, %d tris).", (int)result, p_points.size() / 3));
			return m;
		}
		PxDefaultMemoryOutputStream out;
		ERR_FAIL_COND_V_MSG(!PxCookTriangleMesh(params, desc, out, &result), nullptr, vformat("PhysX: triangle mesh cooking failed (result %d, %d tris).", (int)result, p_points.size() / 3));
		save_to_disk(p_kind, p_key, out);
		PxDefaultMemoryInputData in(out.getData(), out.getSize());
		return p_physics->createTriangleMesh(in);
	}
	LocalVector<PxVec3> pts;
	pts.resize(p_points.size());
	for (int i = 0; i < p_points.size(); i++) {
		pts[i] = to_px(p_points[i]);
	}
	PxConvexMeshDesc desc;
	desc.points.count = pts.size();
	desc.points.stride = sizeof(PxVec3);
	desc.points.data = pts.ptr();
	desc.flags = PxConvexFlag::eCOMPUTE_CONVEX | PxConvexFlag::eDISABLE_MESH_VALIDATION | PxConvexFlag::eFAST_INERTIA_COMPUTATION;
	PxConvexMeshCookingResult::Enum result = PxConvexMeshCookingResult::eSUCCESS;
	if (!disk) {
		PxConvexMesh *m = PxCreateConvexMesh(params, desc, *PxGetStandaloneInsertionCallback(), &result);
		ERR_FAIL_NULL_V_MSG(m, nullptr, vformat("PhysX: convex hull cooking failed (result %d).", (int)result));
		return m;
	}
	PxDefaultMemoryOutputStream out;
	ERR_FAIL_COND_V_MSG(!PxCookConvexMesh(params, desc, out, &result), nullptr, vformat("PhysX: convex hull cooking failed (result %d).", (int)result));
	save_to_disk(p_kind, p_key, out);
	PxDefaultMemoryInputData in(out.getData(), out.getSize());
	return p_physics->createConvexMesh(in);
}

PxU32 ref_count(PxBase *p_mesh) {
	if (p_mesh->getConcreteType() == PxConcreteType::eCONVEX_MESH) {
		return static_cast<PxConvexMesh *>(p_mesh)->getReferenceCount();
	}
	return static_cast<PxTriangleMesh *>(p_mesh)->getReferenceCount();
}

void acquire_ref(PxBase *p_mesh) {
	if (p_mesh->getConcreteType() == PxConcreteType::eCONVEX_MESH) {
		static_cast<PxConvexMesh *>(p_mesh)->acquireReference();
	} else {
		static_cast<PxTriangleMesh *>(p_mesh)->acquireReference();
	}
}

// Meshes only the cache holds, unused for a minute, go (a prepared mesh is picked up within frames). Under the lock.
void purge_locked(uint64_t p_now) {
	if (p_now - last_purge_usec < 5000000) {
		return;
	}
	last_purge_usec = p_now;
	LocalVector<uint64_t> gone;
	for (const KeyValue<uint64_t, Entry> &kv : entries) {
		if (ref_count(kv.value.mesh) <= 1 && p_now - kv.value.used_usec > 60000000) {
			gone.push_back(kv.key);
		}
	}
	for (uint64_t k : gone) {
		entries[k].mesh->release();
		entries.erase(k);
	}
}

// The mesh for these points, with a reference for the caller.
PxBase *acquire(PxPhysics *p_physics, Kind p_kind, const Vector<Vector3> &p_points, bool p_backface, bool p_prepare, bool *r_cooked) {
	if (r_cooked) {
		*r_cooked = false;
	}
	const uint64_t key = key_of(p_kind, p_points, p_backface);
	const uint64_t now = OS::get_singleton()->get_ticks_usec();
	{
		MutexLock lock(cache_mutex);
		HashMap<uint64_t, Entry>::Iterator it = entries.find(key);
		if (it) {
			it->value.used_usec = now;
			if (!p_prepare) {
				acquire_ref(it->value.mesh);
				stats.memory_hits++;
			}
			return p_prepare ? nullptr : it->value.mesh;
		}
	}
	// Not in memory: from disk, else cooked (outside the lock: another thread can cook the same mesh meanwhile).
	PxBase *mesh = nullptr;
	bool from_disk = false;
	const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	if (disk_cache_on()) {
		mesh = load_from_disk(p_physics, p_kind, key);
		from_disk = mesh != nullptr;
	}
	if (mesh == nullptr) {
		mesh = cook(p_physics, p_kind, key, p_points, p_backface);
	}
	if (mesh == nullptr) {
		return nullptr;
	}
	const uint64_t dt = OS::get_singleton()->get_ticks_usec() - t0;
	if (r_cooked) {
		*r_cooked = true;
	}
	MutexLock lock(cache_mutex);
	if (from_disk) {
		stats.disk_loads++;
		stats.disk_usec += dt;
	} else {
		stats.cooks++;
		stats.cook_usec += dt;
	}
	if (p_prepare) {
		stats.prepared++;
	} else if (Thread::is_main_thread()) {
		stats.main_cooks++;
		stats.main_cook_usec += dt;
	}
	HashMap<uint64_t, Entry>::Iterator it = entries.find(key);
	if (it) {
		mesh->release(); // cooked twice at once: keep the first
		mesh = it->value.mesh;
	} else {
		it = entries.insert(key, Entry{ mesh, now });
	}
	it->value.used_usec = now;
	purge_locked(now);
	if (p_prepare) {
		return nullptr;
	}
	acquire_ref(mesh);
	return mesh;
}

} // namespace

PxTriangleMesh *GodotPhysXCookCache::acquire_triangle_mesh(PxPhysics *p_physics, const Vector<Vector3> &p_faces, bool p_backface, bool *r_cooked) {
	ERR_FAIL_COND_V(p_faces.size() < 3 || p_faces.size() % 3 != 0, nullptr);
	return static_cast<PxTriangleMesh *>(acquire(p_physics, KIND_TRIANGLES, p_faces, p_backface, false, r_cooked));
}

PxConvexMesh *GodotPhysXCookCache::acquire_convex_mesh(PxPhysics *p_physics, const Vector<Vector3> &p_points, bool *r_cooked) {
	ERR_FAIL_COND_V(p_points.size() < 4, nullptr);
	return static_cast<PxConvexMesh *>(acquire(p_physics, KIND_CONVEX, p_points, false, false, r_cooked));
}

void GodotPhysXCookCache::prepare(PxPhysics *p_physics, const Variant &p_data) {
	if (p_physics == nullptr || !GLOBAL_GET_CACHED(bool, "physics/physx_3d/cooking/cook_on_loading_threads")) {
		return;
	}
	// The same forms GodotPhysXShape3D::set_data() reads: a concave shape's Dictionary of faces, a convex shape's points.
	if (p_data.get_type() == Variant::DICTIONARY) {
		const Dictionary d = p_data;
		if (!d.has("faces")) {
			return; // a capsule, cylinder or height map: nothing slow to do ahead
		}
		const Vector<Vector3> faces = d["faces"];
		if (faces.size() >= 3 && faces.size() % 3 == 0) {
			acquire(p_physics, KIND_TRIANGLES, faces, d.get("backface_collision", false), true, nullptr);
		}
	} else if (p_data.get_type() == Variant::PACKED_VECTOR3_ARRAY) {
		const Vector<Vector3> points = p_data;
		if (points.size() >= 4) {
			acquire(p_physics, KIND_CONVEX, points, false, true, nullptr);
		}
	}
}

Dictionary GodotPhysXCookCache::get_stats() {
	MutexLock lock(cache_mutex);
	Dictionary d;
	d["cooks"] = (int64_t)stats.cooks;
	d["cook_ms"] = stats.cook_usec / 1000.0;
	d["disk_loads"] = (int64_t)stats.disk_loads;
	d["disk_ms"] = stats.disk_usec / 1000.0;
	d["memory_hits"] = (int64_t)stats.memory_hits;
	d["prepared"] = (int64_t)stats.prepared;
	d["main_thread_cooks"] = (int64_t)stats.main_cooks;
	d["main_thread_cook_ms"] = stats.main_cook_usec / 1000.0;
	d["entries"] = entries.size();
	return d;
}

void GodotPhysXCookCache::clear() {
	MutexLock lock(cache_mutex);
	for (KeyValue<uint64_t, Entry> &kv : entries) {
		kv.value.mesh->release();
	}
	entries.clear();
}
