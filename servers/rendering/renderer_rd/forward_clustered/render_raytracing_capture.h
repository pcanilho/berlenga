/**************************************************************************/
/*  render_raytracing_capture.h                                           */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#pragma once

#include "core/math/rect2.h"
#include "core/math/transform_3d.h"
#include "core/string/string_name.h"
#include "core/templates/hashfuncs.h"
#include "core/templates/local_vector.h"
#include "core/templates/span.h"
#include "core/templates/vector.h"

#include <cstdint>

// Decides which surfaces the path tracer builds from their captured raster vertex() output.
class RTVertexCapture {
public:
	enum Mode : uint8_t {
		MODE_AUTOMATIC,
		MODE_OPT_IN,
		MODE_DISABLED,
	};

	// Must match the option order of the rt_vertex render mode group.
	enum ShaderOverride : uint8_t {
		OVERRIDE_AUTO,
		OVERRIDE_DYNAMIC,
		OVERRIDE_STATIC,
		OVERRIDE_FROZEN, // Recaptured only when its source, deformation or instances change.
	};

	enum Dependency : uint32_t {
		DEP_TIME = 1 << 0,
		DEP_CAMERA = 1 << 1,
		DEP_MODEL_TRANSFORM = 1 << 2,
		DEP_INSTANCE_UNIFORMS = 1 << 3,
		DEP_MATERIAL_UNIFORMS = 1 << 4,
		DEP_GLOBAL_UNIFORMS = 1 << 5,
		DEP_ALL = (1 << 6) - 1,
		DEP_UNKNOWN = 0xFFFFFFFFu,
	};

	struct VertexDependencies {
		uint32_t mask = DEP_UNKNOWN;
		Vector<StringName> global_uniforms;
		// Material sampler uniforms vertex() reads: their textures' content versions join the material stamp, so a
		// texture rewritten in place (ImageTexture.update) recaptures the surface though no parameter changed.
		Vector<StringName> material_textures;
	};

	// Recorded regardless of the mode, so the mode can change at runtime without recompiling.
	struct ShaderTraits {
		ShaderOverride override_mode = OVERRIDE_AUTO;
		bool writes_vertex = false; // The injected billboard code doesn't count.
		bool writes_modelview = false; // PROJECTION_MATRIX writes don't count: captures are in view space.
		bool particle_trails = false;
		// vertex() writes something the path tracer's hit keeps (a varying, UV, UV2 or COLOR), so the hit re-runs it
		// on the rest inputs the capture stores (REST_INPUTS) rather than on the displaced hit point.
		bool keeps_vertex_outputs = false;
		// rt_vertex_hit_no_inputs: at a hit (IN_RAY_TRACING) vertex() reads none of its VERTEX, NORMAL, TANGENT and
		// BINORMAL for what it hands on, so captures leave the rest inputs out (half their size).
		bool hit_no_inputs = false;
		// vertex() writes RT_KEEP_0 (to RT_KEEP_2): what a hit needs of it that is one value over the whole copy, stored
		// once a copy with each capture and rest record, so that a hit reads it instead of working it out again
		// (docs/ideas/grass.md, "A hit reads what its blade kept"). With far_rest only the captures of cages store them: a
		// captured plant has its shape and its normals, so its hits need none (docs/ideas/tetrahedral-cages.md).
		bool keeps_values = false;
		// rt_vertex_far_rest: vertex() only moves a real mesh (wind sway, not a shape built from a stand-in strip),
		// so far from the camera and out of its view the path tracer may trace the rest mesh instead of a capture.
		bool far_rest = false;
		// rt_vertex_far_rigid: rt_vertex_far_rest, and where the capture budget rests it in view it traces the rest mesh
		// as rigid instances, with no tetrahedral cage (NVIDIA's massive dynamic foliage, HPG 2026: rigid past the
		// animation cutoff). For fields of many small copies, such as grass blades, whose cages would cost more than
		// their sway shows.
		bool far_rigid = false;
		// rt_vertex_rest_variants: past the rest distance each copy may be traced as an instance of one of a few shared
		// rest shapes, captured with IN_RT_REST on from canonical instance data (the material's owner says which:
		// GrassField3D.get_rest_variant_custom), scaled per copy (docs/ideas/grass.md, "Rest variants").
		bool rest_variants = false;
		// vertex() writes DISPLACEMENT: the path tracer dices the surface first (tessellated displacement).
		bool displaces = false;
		VertexDependencies dependencies;
		uint32_t code_version = 0;
	};

	// The injected billboard code reads the camera and model transform. Frozen shaders have no dependencies.
	static constexpr uint32_t surface_dependencies(const ShaderTraits &p_traits, bool p_camera_billboard) {
		if (p_traits.override_mode == OVERRIDE_FROZEN) {
			return 0;
		}
		// rt_vertex_dynamic: recaptured every frame. vertex() may read what no stamp sees, such as a texture a compute
		// pass rewrites in place (simulated cloth): its uniforms, and so the material stamp, never change.
		const uint32_t every_frame = p_traits.override_mode == OVERRIDE_DYNAMIC ? uint32_t(DEP_TIME) : 0u;
		return p_traits.dependencies.mask | every_frame | (p_camera_billboard ? uint32_t(DEP_CAMERA | DEP_MODEL_TRANSFORM) : 0u);
	}

	struct Stamps {
		uint64_t frame = 0;
		uint64_t global_uniforms = 0;
		uint64_t camera = 0;
		uint64_t model_transform = 0;
		uint64_t instance_uniforms = 0;
		uint64_t instance_uniforms_version = UINT64_MAX; // Not compared; allows reusing instance_uniforms.
		uint64_t material = 0;
		uint64_t deformation = 0; // Compared for every shader.
		uint64_t instances = 0; // Compared for every shader.
		uint64_t source = 0; // Any change rebuilds.
		// The owner records a capture of some only holds (plant-assemblies.md 7c, 7e): a change rebuilds, the last
		// capture traced until then (RTCaptureState::records).
		uint64_t records = 0;
		uint64_t cage_blends = 0; // How far each of them is on its way to its cage (RTRecordSplit::cage_blend).
		uint32_t mode_version = 0; // Any change rebuilds.
		// Set after needs_recapture() compared the rest (RenderRaytracing::_apply_capture_instance()).
		uint64_t displacement_fade = 0; // RTDisplacementDicer::get_fade_stamp(): the relief's fade follows the camera.
		bool diced = false; // Captured from its dice mesh.
	};

	enum Recapture : uint8_t {
		RECAPTURE_NONE,
		RECAPTURE_UPDATE,
		RECAPTURE_REBUILD,
	};

	static constexpr uint32_t changed_dependencies(const Stamps &p_previous, const Stamps &p_current) {
		return (p_previous.frame != p_current.frame ? uint32_t(DEP_TIME) : 0u) |
				(p_previous.global_uniforms != p_current.global_uniforms ? uint32_t(DEP_GLOBAL_UNIFORMS) : 0u) |
				(p_previous.camera != p_current.camera ? uint32_t(DEP_CAMERA) : 0u) |
				(p_previous.model_transform != p_current.model_transform ? uint32_t(DEP_MODEL_TRANSFORM) : 0u) |
				(p_previous.instance_uniforms != p_current.instance_uniforms ? uint32_t(DEP_INSTANCE_UNIFORMS) : 0u) |
				(p_previous.material != p_current.material ? uint32_t(DEP_MATERIAL_UNIFORMS) : 0u);
	}

	static constexpr Recapture needs_recapture(bool p_has_capture, const Stamps &p_previous, const Stamps &p_current, uint32_t p_dependencies) {
		if (!p_has_capture || p_previous.mode_version != p_current.mode_version || p_previous.source != p_current.source || p_previous.records != p_current.records) {
			return RECAPTURE_REBUILD;
		}
		if ((changed_dependencies(p_previous, p_current) & p_dependencies) != 0 || p_previous.deformation != p_current.deformation || p_previous.cage_blends != p_current.cage_blends ||
				p_previous.instances != p_current.instances) {
			return RECAPTURE_UPDATE;
		}
		return RECAPTURE_NONE;
	}

	struct GlobalUniformValue {
		Span<const float> buffer;
		uint64_t texture = 0;
	};

	// Names are looked up on every call, so globals added, removed or retyped since are read correctly.
	template <typename GetValue>
	static uint64_t global_uniforms_stamp(const Vector<StringName> &p_names, const GetValue &p_get_value) {
		uint32_t lanes[2] = { HASH_MURMUR3_SEED, 0x9E3779B9u };
		for (const StringName &name : p_names) {
			const GlobalUniformValue value = p_get_value(name);
			const int bytes = int(value.buffer.size() * sizeof(float));
			for (uint32_t &lane : lanes) {
				lane = hash_murmur3_one_64(value.texture, hash_murmur3_one_32(uint32_t(bytes), hash_murmur3_buffer(value.buffer.ptr(), bytes, lane)));
			}
		}
		return (uint64_t(lanes[1]) << 32) | lanes[0];
	}

	// The globals of one region (RenderingServer.global_shader_parameter_set_region) and their global_uniforms_stamp().
	struct GlobalRegionStamp {
		Rect2 region; // World x and z.
		uint64_t stamp = 0;
	};

	// p_stamp, of the globals that reach everywhere, with those of the regions p_bounds touches. A surface a region
	// comes to or leaves changes stamp once, one outside it never does.
	static uint64_t global_region_stamp(uint64_t p_stamp, const LocalVector<GlobalRegionStamp> &p_regions, const AABB &p_bounds) {
		uint64_t stamp = p_stamp;
		for (const GlobalRegionStamp &entry : p_regions) {
			if (!entry.region.has_area()) {
				continue;
			}
			const Vector2 end = entry.region.get_end();
			if (p_bounds.position.x <= end.x && p_bounds.position.x + p_bounds.size.x >= entry.region.position.x &&
					p_bounds.position.z <= end.y && p_bounds.position.z + p_bounds.size.z >= entry.region.position.y) {
				stamp = (stamp ^ entry.stamp) * 0x9E3779B97F4A7C15ull;
				stamp ^= stamp >> 32;
			}
		}
		return stamp;
	}

	static constexpr bool needs_capture(const ShaderTraits &p_traits, Mode p_mode) {
		if (p_mode == MODE_DISABLED || p_traits.override_mode == OVERRIDE_STATIC) {
			return false;
		}
		if (p_traits.override_mode == OVERRIDE_DYNAMIC || p_traits.override_mode == OVERRIDE_FROZEN || p_traits.particle_trails) {
			return true;
		}
		return p_mode == MODE_AUTOMATIC && (p_traits.writes_vertex || p_traits.writes_modelview);
	}

	// What follows a capture's displaced block: vertex()'s inputs in the same layout, or the RT_KEEP_* values of each copy.
	enum RestBlock : uint8_t {
		REST_NONE,
		REST_INPUTS,
		REST_KEPT,
	};
	static constexpr uint32_t KEPT_WORDS = 12; // RT_KEEP_0 to RT_KEEP_2.

	static constexpr uint64_t rest_block_bytes(RestBlock p_kind, uint64_t p_block_bytes, uint64_t p_instances) {
		return p_kind == REST_INPUTS ? p_block_bytes : (p_kind == REST_KEPT ? p_instances * KEPT_WORDS * 4u : 0u);
	}

	// float3 positions (instance * V + vertex), then the packed TBN block when the mesh has normals.
	// Must match the deformed and merged MultiMesh vertex buffers BLASes are built from.
	// With REST_INPUTS, a second block of the same layout follows: the vertex() inputs (VERTEX, NORMAL, TANGENT,
	// BINORMAL) in the same capture space, which the hit interpolates and re-runs vertex() on for its varyings.
	struct Layout {
		uint32_t vertex_count = 0;
		uint32_t instance_count = 1;
		bool has_normal = false;
		bool has_tangent = false; // Only stored together with the normal.
		RestBlock rest_block = REST_NONE;
		// A mesh part under MultiMesh records (RenderingServer.mesh_set_parts): the part records each record draws
		// (thinned as raster thins them at the capture's level of detail); 0: not such a part.
		uint32_t assembly_parts = 0;
		// A capture of some owner records only (RenderRaytracing::RecordSplit, plant-assemblies.md step 7c): the hash
		// of their list, so a capture of another set of records is rebuilt. 0: every owner record.
		uint64_t records_hash = 0;
		uint32_t records_total = 0; // With records_hash: the copies all owner records would take.
		uint32_t cage_blends_hash = 0; // RTRecordSplit::cage_blends_hash.

		constexpr uint64_t point_count() const { return uint64_t(vertex_count) * instance_count; }
		constexpr uint64_t point_index(uint32_t p_instance, uint32_t p_vertex) const { return uint64_t(p_instance) * vertex_count + p_vertex; }
		constexpr uint32_t tbn_stride() const { return has_normal ? (has_tangent ? 8u : 4u) : 0u; }
		constexpr uint64_t position_bytes() const { return point_count() * 12u; }
		// Bytes of the displaced block; the rest block, when present, starts here.
		constexpr uint64_t block_bytes() const { return point_count() * (12u + tbn_stride()); }
		constexpr uint64_t total_bytes() const { return block_bytes() + rest_block_bytes(rest_block, block_bytes(), instance_count); }
	};

	static constexpr RestBlock needed_rest_block(const ShaderTraits &p_traits) {
		return p_traits.keeps_values && !p_traits.far_rest ? REST_KEPT : (p_traits.keeps_vertex_outputs ? REST_INPUTS : REST_NONE);
	}

	struct Instances {
		uint32_t count = 0;
		uint32_t records_per_instance = 1;
		uint32_t stride = 0; // In floats.
	};

	// A particle_trails shader draws one instance per particle and reads its trail_steps consecutive records.
	static constexpr Instances drawn_instances(uint32_t p_records, uint32_t p_record_stride, uint32_t p_trail_steps, bool p_uses_trails) {
		const uint32_t per_instance = p_uses_trails && p_trail_steps > 1 ? p_trail_steps : 1u;
		return Instances{ p_records / per_instance, per_instance, p_record_stride * per_instance };
	}

	enum DrawFlags : uint32_t {
		DRAW_FLAG_NORMAL = 1u << 0,
		DRAW_FLAG_TANGENT = 1u << 1,
		DRAW_FLAG_REST = 1u << 2,
		DRAW_FLAG_IN_REST = 1u << 3, // IN_RT_REST true: rest variant captures and the rest record pass.
		DRAW_FLAG_RECORDS = 1u << 4, // The rest record pass: 16 words a copy, written by its vertex 0.
		DRAW_FLAG_IN_CAGE = 1u << 5, // IN_RT_CAGE true: a tetrahedral cage's corners.
		DRAW_FLAG_KEEP = 1u << 6, // RT_KEEP_0 to 2 at kept_offset, KEPT_WORDS a copy, written by its vertex 0.
	};

	// Must match RTCaptureDraw in rt_capture_inc.glsl (std430).
	struct DrawParams {
		float view_to_local[12] = {};
		uint32_t position_offset = 0; // In words.
		uint32_t tbn_offset = 0; // In words.
		uint32_t vertex_count = 0;
		uint32_t flags = 0;
		float dead_position[3] = {}; // Where culled instances and non-finite points collapse to.
		uint32_t kept_offset = 0; // In words; read with DRAW_FLAG_KEEP.
		uint32_t rest_position_offset = 0; // In words; read with DRAW_FLAG_REST.
		uint32_t rest_tbn_offset = 0; // In words.
		// A capture of some owner records only: 1 + the first word of its owner record list in the capture records
		// buffer (RenderRaytracing::capture_records_buffer); 0: the draw's record slots are the owner records.
		uint32_t record_list = 0;
		// A diced capture's point spacing: per metre of distance from the camera, plus a constant (orthographic).
		float dice_spacing_per_metre = 0.0f;
		float dice_spacing = 0.0f;
		// Drawn records a merged MultiMesh capture collapses to dead_position (diced on their own), in the capture
		// records buffer from word skip_first.
		uint32_t skip_first = 0;
		uint32_t skip_count = 0;
		// Displacement fade (RTDisplacementDicer::get_view_fade()): scale 0 without one.
		float fade_scale = 0.0f;
		float fade_bias = 0.0f;
		float pixel_per_metre = 0.0f;
		float pixel = 0.0f;
		// The dicing outside the view (RTDisplacementDicer::get_view_off_view()): its scale, and the view's sides. The rest
		// record pass is never diced: there view_sides holds the main camera's position vertex() reads.
		float off_view_scale = 0.0f;
		float view_sides[4] = {};

		// Params made for the arena's start, of a capture p_words into it.
		void move_by(uint32_t p_words) {
			position_offset += p_words;
			tbn_offset += p_words;
			kept_offset += p_words;
			rest_position_offset += p_words;
			rest_tbn_offset += p_words;
		}
	};
	static_assert(sizeof(DrawParams) == 144, "Must match RTCaptureDraw in rt_capture_inc.glsl.");

	// p_arena_offset must be 4-byte aligned. p_dead_position is in capture space.
	static DrawParams make_draw_params(const Layout &p_layout, uint32_t p_arena_offset, const Transform3D &p_local_to_world, const Transform3D &p_camera, const Vector3 &p_dead_position) {
		DrawParams params;
		const Transform3D view_to_local = p_local_to_world.affine_inverse() * p_camera;
		for (int row = 0; row < 3; row++) {
			params.view_to_local[row * 4 + 0] = float(view_to_local.basis.rows[row][0]);
			params.view_to_local[row * 4 + 1] = float(view_to_local.basis.rows[row][1]);
			params.view_to_local[row * 4 + 2] = float(view_to_local.basis.rows[row][2]);
			params.view_to_local[row * 4 + 3] = float(view_to_local.origin[row]);
		}
		params.position_offset = p_arena_offset / 4u;
		params.tbn_offset = uint32_t((p_arena_offset + p_layout.position_bytes()) / 4u);
		params.vertex_count = p_layout.vertex_count;
		params.flags = (p_layout.has_normal ? uint32_t(DRAW_FLAG_NORMAL) : 0u) | (p_layout.has_normal && p_layout.has_tangent ? uint32_t(DRAW_FLAG_TANGENT) : 0u) |
				(p_layout.rest_block == REST_INPUTS ? uint32_t(DRAW_FLAG_REST) : 0u) | (p_layout.rest_block == REST_KEPT ? uint32_t(DRAW_FLAG_KEEP) : 0u);
		const uint64_t rest_base = uint64_t(p_arena_offset) + p_layout.block_bytes();
		params.kept_offset = uint32_t(rest_base / 4u);
		params.rest_position_offset = params.kept_offset;
		params.rest_tbn_offset = uint32_t((rest_base + p_layout.position_bytes()) / 4u);
		params.dead_position[0] = float(p_dead_position.x);
		params.dead_position[1] = float(p_dead_position.y);
		params.dead_position[2] = float(p_dead_position.z);
		return params;
	}
};
