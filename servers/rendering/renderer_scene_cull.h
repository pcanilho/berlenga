/**************************************************************************/
/*  renderer_scene_cull.h                                                 */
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

#include "core/math/dynamic_bvh.h"
#include "core/math/transform_interpolator.h"
#include "core/os/frame_cpu_stats.h"
#include "core/templates/bin_sorted_array.h"
#include "core/templates/local_vector.h"
#include "core/templates/paged_allocator.h"
#include "core/templates/paged_array.h"
#include "core/templates/pass_func.h"
#include "core/templates/rid_owner.h"
#include "core/templates/self_list.h"
#include "servers/rendering/instance_uniforms.h"
#include "servers/rendering/renderer_scene_occlusion_cull.h"
#include "servers/rendering/renderer_scene_render.h"
#include "servers/rendering/rendering_method.h"
#include "servers/rendering/rendering_server_globals.h"
#include "servers/rendering/rendering_server_types.h"
#include "servers/rendering/storage/shadow_turns.h"
#include "servers/rendering/storage/shadow_view_slots.h"
#include "servers/rendering/storage/utilities.h"

class RenderingLightCuller;

class RendererSceneCull : public RenderingMethod {
public:
	RendererSceneRender *scene_render = nullptr;

	// Geometry counterpart of RendererLightStorage::is_shadow_drawn_by().
	_FORCE_INLINE_ static bool is_shadow_cast_by(RSE::ShadowCastingSetting p_setting, BitField<RSE::ShadowRenderer> p_renderers, RSE::ShadowRenderer p_renderer) {
		if (p_setting == RSE::SHADOW_CASTING_SETTING_OFF || (p_setting == RSE::SHADOW_CASTING_SETTING_SELF_SHADOWING && p_renderer != RSE::SHADOW_RENDERER_PATH_TRACER)) {
			return false;
		}
		return p_renderers.has_flag(p_renderer);
	}

	enum {
		SDFGI_MAX_CASCADES = 8,
		SDFGI_MAX_REGIONS_PER_CASCADE = 3,
		MAX_INSTANCE_PAIRS = 32,
		MAX_UPDATE_SHADOWS = 512
	};

	uint64_t render_pass;

	static RendererSceneCull *singleton;

	/* EVENT QUEUING */

	void tick();
	void pre_draw(bool p_will_draw);

	/* CAMERA API */

	struct Camera {
		enum Type {
			PERSPECTIVE,
			ORTHOGONAL,
			FRUSTUM
		};
		Type type;
		float fov;
		float znear, zfar;
		float size;
		Vector2 offset;
		uint32_t visible_layers;
		bool vaspect;
		RID env;
		RID attributes;
		RID compositor;

		Transform3D transform;

		Camera() {
			visible_layers = 0xFFFFFFFF;
			fov = 75;
			type = PERSPECTIVE;
			znear = 0.05;
			zfar = 4000;
			size = 1.0;
			offset = Vector2();
			vaspect = false;
		}
	};

	mutable RID_Owner<Camera, true> camera_owner;

	virtual RID camera_allocate();
	virtual void camera_initialize(RID p_rid);

	virtual void camera_set_perspective(RID p_camera, float p_fovy_degrees, float p_z_near, float p_z_far);
	virtual void camera_set_orthogonal(RID p_camera, float p_size, float p_z_near, float p_z_far);
	virtual void camera_set_frustum(RID p_camera, float p_size, Vector2 p_offset, float p_z_near, float p_z_far);
	virtual void camera_set_transform(RID p_camera, const Transform3D &p_transform);
	virtual void camera_set_cull_mask(RID p_camera, uint32_t p_layers);
	virtual void camera_set_environment(RID p_camera, RID p_env);
	virtual void camera_set_camera_attributes(RID p_camera, RID p_attributes);
	virtual void camera_set_compositor(RID p_camera, RID p_compositor);
	virtual void camera_set_use_vertical_aspect(RID p_camera, bool p_enable);
	virtual bool is_camera(RID p_camera) const;

	/* OCCLUDER API */

	virtual RID occluder_allocate();
	virtual void occluder_initialize(RID p_occluder);
	virtual void occluder_set_mesh(RID p_occluder, const PackedVector3Array &p_vertices, const PackedInt32Array &p_indices);

	/* VISIBILITY NOTIFIER API */

	RendererSceneOcclusionCull *dummy_occlusion_culling = nullptr;

	/* SCENARIO API */

	struct Instance;

	struct PlaneSign {
		_ALWAYS_INLINE_ PlaneSign() {}
		_ALWAYS_INLINE_ PlaneSign(const Plane &p_plane) {
			if (p_plane.normal.x > 0) {
				signs[0] = 0;
			} else {
				signs[0] = 3;
			}
			if (p_plane.normal.y > 0) {
				signs[1] = 1;
			} else {
				signs[1] = 4;
			}
			if (p_plane.normal.z > 0) {
				signs[2] = 2;
			} else {
				signs[2] = 5;
			}
		}

		uint32_t signs[3];
	};

	struct Frustum {
		Vector<Plane> planes;
		Vector<PlaneSign> plane_signs;
		const Plane *planes_ptr;
		const PlaneSign *plane_signs_ptr;
		uint32_t plane_count;

		_ALWAYS_INLINE_ Frustum() {}
		_ALWAYS_INLINE_ Frustum(const Frustum &p_frustum) {
			planes = p_frustum.planes;
			plane_signs = p_frustum.plane_signs;

			planes_ptr = planes.ptr();
			plane_signs_ptr = plane_signs.ptr();
			plane_count = p_frustum.plane_count;
		}
		_ALWAYS_INLINE_ void operator=(const Frustum &p_frustum) {
			planes = p_frustum.planes;
			plane_signs = p_frustum.plane_signs;

			planes_ptr = planes.ptr();
			plane_signs_ptr = plane_signs.ptr();
			plane_count = p_frustum.plane_count;
		}
		_ALWAYS_INLINE_ Frustum(const Vector<Plane> &p_planes) {
			planes = p_planes;
			planes_ptr = planes.ptrw();
			plane_count = planes.size();
			for (int i = 0; i < planes.size(); i++) {
				PlaneSign ps(p_planes[i]);
				plane_signs.push_back(ps);
			}

			plane_signs_ptr = plane_signs.ptr();
		}
	};

	struct InstanceBounds {
		// Efficiently store instance bounds.
		// Because bounds checking is performed first,
		// keep it separated from data.

		real_t bounds[6];
		_ALWAYS_INLINE_ InstanceBounds() {}

		_ALWAYS_INLINE_ InstanceBounds(const AABB &p_aabb) {
			bounds[0] = p_aabb.position.x;
			bounds[1] = p_aabb.position.y;
			bounds[2] = p_aabb.position.z;
			bounds[3] = p_aabb.position.x + p_aabb.size.x;
			bounds[4] = p_aabb.position.y + p_aabb.size.y;
			bounds[5] = p_aabb.position.z + p_aabb.size.z;
		}
		_ALWAYS_INLINE_ bool in_frustum(const Frustum &p_frustum) const {
			// This is not a full SAT check and the possibility of false positives exist,
			// but the tradeoff vs performance is still very good.

			for (uint32_t i = 0; i < p_frustum.plane_count; i++) {
				Vector3 min(
						bounds[p_frustum.plane_signs_ptr[i].signs[0]],
						bounds[p_frustum.plane_signs_ptr[i].signs[1]],
						bounds[p_frustum.plane_signs_ptr[i].signs[2]]);

				if (p_frustum.planes_ptr[i].distance_to(min) >= 0.0) {
					return false;
				}
			}

			return true;
		}
		_ALWAYS_INLINE_ bool in_aabb(const AABB &p_aabb) const {
			Vector3 end = p_aabb.position + p_aabb.size;

			if (bounds[0] >= end.x) {
				return false;
			}
			if (bounds[3] <= p_aabb.position.x) {
				return false;
			}
			if (bounds[1] >= end.y) {
				return false;
			}
			if (bounds[4] <= p_aabb.position.y) {
				return false;
			}
			if (bounds[2] >= end.z) {
				return false;
			}
			if (bounds[5] <= p_aabb.position.z) {
				return false;
			}

			return true;
		}
	};

	struct InstanceVisibilityNotifierData;

	struct InstanceData {
		// Store instance pointer as well as common instance processing information,
		// to make processing more cache friendly.
		enum Flags : uint32_t {
			FLAG_BASE_TYPE_MASK = 0xFF,
			FLAG_CAST_SHADOWS = (1 << 8),
			FLAG_CAST_SHADOWS_ONLY = (1 << 9),
			FLAG_REDRAW_IF_VISIBLE = (1 << 10),
			FLAG_GEOM_LIGHTING_DIRTY = (1 << 11),
			FLAG_GEOM_REFLECTION_DIRTY = (1 << 12),
			FLAG_GEOM_DECAL_DIRTY = (1 << 13),
			FLAG_GEOM_VOXEL_GI_DIRTY = (1 << 14),
			FLAG_LIGHTMAP_CAPTURE = (1 << 15),
			FLAG_USES_BAKED_LIGHT = (1 << 16),
			FLAG_USES_MESH_INSTANCE = (1 << 17),
			FLAG_REFLECTION_PROBE_DIRTY = (1 << 18),
			FLAG_IGNORE_OCCLUSION_CULLING = (1 << 19),
			FLAG_VISIBILITY_DEPENDENCY_NEEDS_CHECK = (3 << 20), // 2 bits, overlaps with the other vis. dependency flags
			FLAG_VISIBILITY_DEPENDENCY_HIDDEN_CLOSE_RANGE = (1 << 20),
			FLAG_VISIBILITY_DEPENDENCY_HIDDEN = (1 << 21),
			FLAG_VISIBILITY_DEPENDENCY_FADE_CHILDREN = (1 << 22),
			FLAG_GEOM_PROJECTOR_SOFTSHADOW_DIRTY = (1 << 23),
			FLAG_IGNORE_ALL_CULLING = (1 << 24),
		};

		uint32_t flags = 0;
		uint32_t layer_mask = 0; //for fast layer-mask discard
		RID base_rid;
		union {
			uint64_t instance_data_rid;
			RenderGeometryInstance *instance_geometry;
			InstanceVisibilityNotifierData *visibility_notifier = nullptr;
		};
		Instance *instance = nullptr;
		int32_t parent_array_index = -1;
		int32_t visibility_index = -1;

		// Each time occlusion culling determines an instance is visible,
		// set this to occlusion_frame plus some delay.
		// Once the timeout is reached, allow the instance to be occlusion culled.
		// This creates a delay for occlusion culling, which prevents flickering
		// when jittering the raster occlusion projection.
		uint64_t occlusion_timeout = 0;
	};

	struct InstanceVisibilityData {
		uint64_t viewport_state = 0;
		int32_t array_index = -1;
		RSE::VisibilityRangeFadeMode fade_mode = RSE::VISIBILITY_RANGE_FADE_DISABLED;
		Vector3 position;
		Instance *instance = nullptr;
		float range_begin = 0.0f;
		float range_end = 0.0f;
		float range_begin_margin = 0.0f;
		float range_end_margin = 0.0f;
		float children_fade_alpha = 1.0f;
		// A MultiMesh fading itself: half its box's diagonal. Where the GPU picks each record's form by the record's own
		// distance (rendering/gpu_driven/multimesh_visibility_range), the range test widens by it, so the cell is
		// drawn while any of its records may be in range (docs/ideas/gpu-driven-plants.md, step 4).
		float record_slack = 0.0f;
		// Of a crowd and its cards (Instance::CrowdCards): the range the instance was given, for what draws it whole.
		uint8_t crowd_cards = 0;
		float own_begin = 0.0f;
		float own_end = 0.0f;
	};

	class VisibilityArray : public BinSortedArray<InstanceVisibilityData> {
		_FORCE_INLINE_ virtual void _update_idx(InstanceVisibilityData &r_element, uint64_t p_idx) {
			r_element.instance->visibility_index = p_idx;
			if (r_element.instance->scenario && r_element.instance->array_index != -1) {
				r_element.instance->scenario->instance_data[r_element.instance->array_index].visibility_index = p_idx;
			}
		}
	};

	PagedArrayPool<InstanceBounds> instance_aabb_page_pool;
	PagedArrayPool<InstanceData> instance_data_page_pool;
	PagedArrayPool<InstanceVisibilityData> instance_visibility_data_page_pool;

	struct Scenario {
		enum IndexerType {
			INDEXER_GEOMETRY, //for geometry
			INDEXER_VOLUMES, //for everything else
			INDEXER_MAX
		};

		DynamicBVH indexers[INDEXER_MAX];

		RID self;

		List<Instance *> directional_lights;
		RID environment;
		RID fallback_environment;
		RID camera_attributes;
		RID compositor;
		RID reflection_probe_shadow_atlas;
		RID reflection_atlas;
		uint64_t used_viewport_visibility_bits;
		HashMap<RID, uint64_t> viewport_visibility_masks;
		// Per viewport, where a sun's kept shadow layers measure distances to the camera from (shadow_record_eye).
		HashMap<RID, Vector3> viewport_shadow_record_eyes;

		SelfList<Instance>::List instances;

		LocalVector<RID> dynamic_lights;

		PagedArray<InstanceBounds> instance_aabbs;
		PagedArray<InstanceData> instance_data;
		VisibilityArray instance_visibility;

		Scenario() {
			indexers[INDEXER_GEOMETRY].set_index(INDEXER_GEOMETRY);
			indexers[INDEXER_VOLUMES].set_index(INDEXER_VOLUMES);
			used_viewport_visibility_bits = 0;
		}
	};

	int indexer_update_iterations = 0;

	mutable RID_Owner<Scenario, true> scenario_owner;

	static void _instance_pair(Instance *p_A, Instance *p_B);
	static void _instance_unpair(Instance *p_A, Instance *p_B);

	void _instance_update_mesh_instance(Instance *p_instance) const;

	virtual RID scenario_allocate();
	virtual void scenario_initialize(RID p_rid);

	virtual void scenario_set_environment(RID p_scenario, RID p_environment);
	virtual void scenario_set_camera_attributes(RID p_scenario, RID p_attributes);
	virtual void scenario_set_fallback_environment(RID p_scenario, RID p_environment);
	virtual void scenario_set_compositor(RID p_scenario, RID p_compositor);
	void _bake_material_cull(Scenario *p_scenario, RID p_material, const AABB &p_aabb, PagedArray<RenderGeometryInstance *> &r_instances);
	virtual void scenario_bake_material(RID p_scenario, RID p_material, const AABB &p_aabb, const Transform3D &p_camera, const Projection &p_projection, RID p_framebuffer, const Rect2i &p_region);
	virtual void scenario_bake_material_prepare(RID p_framebuffer);
	virtual bool scenario_bake_material_is_ready(RID p_scenario, RID p_material, const AABB &p_aabb);
	virtual Vector3 scenario_get_sun_direction(RID p_scenario);
	virtual void scenario_set_reflection_atlas_size(RID p_scenario, int p_reflection_size, int p_reflection_count);
	virtual bool is_scenario(RID p_scenario) const;
	virtual RID scenario_get_environment(RID p_scenario);
	virtual void scenario_add_viewport_visibility_mask(RID p_scenario, RID p_viewport);
	virtual void scenario_remove_viewport_visibility_mask(RID p_scenario, RID p_viewport);

	/* INSTANCING API */

	struct InstancePair {
		Instance *a = nullptr;
		Instance *b = nullptr;
		SelfList<InstancePair> list_a;
		SelfList<InstancePair> list_b;
		InstancePair() :
				list_a(this), list_b(this) {}
	};

	mutable PagedAllocator<InstancePair> pair_allocator;

	struct InstanceBaseData {
		virtual ~InstanceBaseData() {}
	};

	struct Instance {
		// Read together for every instance a pairing looks at (PairQuery).
		AABB transformed_aabb;
		RSE::InstanceType base_type;
		int32_t array_index = -1;
		bool pair_batched = false; // In pair_pending.

		RID base;

		RID skeleton;
		RID material_override;
		RID material_overlay;
		RID color_material; // the colour pass's own
		RID pick_material; // picks the pixels it draws

		RID mesh_instance; //only used for meshes and when skeleton/blendshapes exist
		// Internal instances drawing the base mesh's parts (mesh_set_parts), following this one's state.
		LocalVector<RID> part_instances;
		RID parts_mesh; // The mesh whose parts part_instances draw (a MultiMesh's mesh can change under it).
		// This is such a part: a part MultiMesh drawn under its base MultiMesh's records (RenderGeometryInstance::
		// set_assembly_part()), or (assembly_single_owner) the base is the part MultiMesh of a single instance's mesh.
		RID assembly_part;
		bool assembly_single_owner = false;
		RID assembly_owner_mesh; // Of a single instance's part: that instance's mesh.
		// A part only the path tracer draws (mesh_set_parts_ray_planes(): a plant's far planes); raster skips it
		// (RenderGeometryInstance::set_ray_only()).
		bool ray_only = false;
		// An animated MultiMesh whose far figures are cards, and the part instance that draws those (multimesh_set_impostor()):
		// the first's records end where the second's begin, at a distance _update_crowd_cards() keeps in step with the views.
		enum CrowdCards : uint8_t {
			CROWD_CARDS_NONE,
			CROWD_CARDS_MESH,
			CROWD_CARDS_CARD,
		};
		static constexpr float CROWD_CARDS_NEVER = 1e20f;
		CrowdCards crowd_cards = CROWD_CARDS_NONE;
		float crowd_cards_distance = CROWD_CARDS_NEVER;
		float crowd_cards_margin = 0.0f;
		// Nonzero on a mesh with parts and its part instances alike: the id under which renderers keep them in step
		// (RenderGeometryInstance::set_assembly_group()).
		uint32_t assembly_group = 0;
		// Instance shader parameters set on it, handed to its parts (which declare their own).
		HashMap<StringName, Variant> part_shader_parameters;

		Transform3D transform;
		bool teleported = false;

		float lod_bias;
		float lod_record_scale = 1.0;
		// Transmittance (smoke) shadow: the peak optical depth of one fully opaque particle (0: casts none).
		float transmittance_shadow_density = 0.0f;

		bool ignore_occlusion_culling;
		bool ignore_all_culling;

		Vector<RID> materials;

		RSE::ShadowCastingSetting cast_shadows;
		BitField<RSE::ShadowRenderer> shadow_renderers = RSE::SHADOW_RENDERER_ALL;
		RSE::RTBlasUpdate rt_blas_update = RSE::RT_BLAS_UPDATE_AUTO;
		double rt_travel = -1.0;
		bool rt_rest_variant_source = false; // Linked as another instance's rest variant.
		uint64_t rt_rest_variant_set = 0; // instance_set_rt_rest_variants(): key of its set in rt_rest_variant_sets.

		bool casts_shadow_in(RSE::ShadowRenderer p_renderer) const { return is_shadow_cast_by(cast_shadows, shadow_renderers, p_renderer); }

		uint32_t layer_mask;
		// Fit in 32 bits.
		bool mirror : 1;
		bool receive_shadows : 1;
		bool visible : 1;
		bool baked_light : 1; // This flag is only to know if it actually did use baked light.
		bool dynamic_gi : 1; // Same as above for dynamic objects.
		bool redraw_if_visible : 1;

		Instance *lightmap = nullptr;
		Rect2 lightmap_uv_scale;
		int lightmap_slice_index;
		uint32_t lightmap_cull_index;
		Vector<Color> lightmap_sh; //spherical harmonic

		AABB aabb;
		AABB prev_transformed_aabb;

		InstanceUniforms instance_uniforms;

		//

		RID self;
		//scenario stuff
		DynamicBVH::ID indexer_id;
		int32_t visibility_index = -1;
		float visibility_range_begin = 0.0f;
		float visibility_range_end = 0.0f;
		float visibility_range_begin_margin = 0.0f;
		float visibility_range_end_margin = 0.0f;
		RSE::VisibilityRangeFadeMode visibility_range_fade_mode = RSE::VISIBILITY_RANGE_FADE_DISABLED;
		Instance *visibility_parent = nullptr;
		HashSet<Instance *> visibility_dependencies;
		uint32_t visibility_dependencies_depth = 0;
		float transparency = 0.0f;
		Scenario *scenario = nullptr;
		SelfList<Instance> scenario_item;

		//aabb stuff
		bool update_aabb;
		bool update_dependencies;

		SelfList<Instance> update_item;

		AABB *custom_aabb = nullptr; // <Zylann> would using aabb directly with a bool be better?
		float extra_margin;
		ObjectID object_id;

		// sorting
		float sorting_offset = 0.0;
		bool use_aabb_center = true;

		Vector<Color> lightmap_target_sh; //target is used for incrementally changing the SH over time, this avoids pops in some corner cases and when going interior <-> exterior

		uint64_t last_frame_pass;

		uint64_t version; // changes to this, and changes to base increase version
		// The frame a change to this instance last made a light's shadow stale: for a while
		// after, it counts among the shadow's moving casters.
		uint64_t shadow_moved_frame = 0;
		uint64_t shadow_started_frame = 0; // When it last started to, after SHADOW_MOVER_FRAMES at rest.
		uint64_t shadow_rested_frame = 0; // The last change before that.
		void shadow_changed(uint64_t p_frame) {
			if (p_frame - shadow_moved_frame > SHADOW_MOVER_FRAMES) {
				shadow_started_frame = p_frame;
				shadow_rested_frame = shadow_moved_frame;
			}
			shadow_moved_frame = p_frame;
		}
		// Most metres a vertex moves from rest by its material alone (wind sway); below 0 unknown. A caster
		// animated by its material alone counts as still in a cached cascade whose texel exceeds four times it.
		float vertex_motion_bound = -1.0f;
		// A MultiMesh with instance bones (rigged trees): its record writes are poses. With a vertex_motion_bound they are
		// sway within it, as a swaying material's (_pose_sway()), not a change.
		bool pose_records = false;
		uint32_t update_causes = 0; // UpdateCause: what queued its update
		bool update_moved_only = false; // Queued by instance_set_transform() and nothing else: its own box is as it was.
		// The frame it entered a scenario.
		uint64_t placed_frame = 0;

		InstanceBaseData *base_data = nullptr;

		SelfList<InstancePair>::List pairs;

		DependencyTracker dependency_tracker;

		static void dependency_changed(Dependency::DependencyChangedNotification p_notification, DependencyTracker *tracker) {
			Instance *instance = (Instance *)tracker->userdata;
			FrameCpuStats::count(FrameCpuStats::DIRTY_DEPENDENCY_NOTIFY);
			switch (p_notification) {
				case Dependency::DEPENDENCY_CHANGED_SKELETON_DATA:
				case Dependency::DEPENDENCY_CHANGED_SKELETON_BONES: {
					singleton->_instance_queue_update(instance, true, false);

				} break;
				case Dependency::DEPENDENCY_CHANGED_AABB: {
					// A MultiMesh's box follows its records: a pose's when they are sway.
					singleton->_instance_queue_update(instance, true, false, singleton->_pose_sway(instance) ? UPDATE_CAUSE_POSE : UPDATE_CAUSE_ANY);
				} break;
				case Dependency::DEPENDENCY_CHANGED_MULTIMESH_VISIBLE_INSTANCES:
				case Dependency::DEPENDENCY_CHANGED_MATERIAL: {
					singleton->_instance_queue_update(instance, false, true);
				} break;
				case Dependency::DEPENDENCY_CHANGED_MULTIMESH_DATA: {
					// Instance records written (with a custom AABB, nothing else tells): the instance changed,
					// so cached shadows (still casters' layers and pages) see it move. Bone poses within the
					// instance's vertex_motion_bound are sway instead (_shadow_caster_moving()).
					singleton->_instance_queue_update(instance, false, false, singleton->_pose_sway(instance) ? UPDATE_CAUSE_POSE : UPDATE_CAUSE_ANY);
				} break;
				case Dependency::DEPENDENCY_CHANGED_MESH_VERTICES: {
					// Kept shadows only, as below; whatever the instance's vertex_motion_bound, for that is its material's motion.
					singleton->_instance_queue_update(instance, false, false);
				} break;
				case Dependency::DEPENDENCY_CHANGED_SHADOW_SHAPE: {
					// Only kept shadows need telling: everything else reads the new values as it draws. A material's motion
					// within the instance's vertex_motion_bound is sway (_shadow_caster_moving()).
					if (instance->vertex_motion_bound < 0.0f) {
						singleton->_instance_queue_update(instance, false, false);
					}
				} break;
				case Dependency::DEPENDENCY_CHANGED_MESH:
				case Dependency::DEPENDENCY_CHANGED_PARTICLES:
				case Dependency::DEPENDENCY_CHANGED_MULTIMESH:
				case Dependency::DEPENDENCY_CHANGED_DECAL:
				case Dependency::DEPENDENCY_CHANGED_LIGHT: {
					singleton->_instance_queue_update(instance, true, true);
				} break;
				case Dependency::DEPENDENCY_CHANGED_REFLECTION_PROBE:
				case Dependency::DEPENDENCY_CHANGED_LIGHT_SOFT_SHADOW_AND_PROJECTOR:
				case Dependency::DEPENDENCY_CHANGED_CULL_MASK: {
					//requires repairing
					if (instance->indexer_id.is_valid()) {
						singleton->_unpair_instance(instance);
						singleton->_instance_queue_update(instance, true, true);
					}

				} break;
				default: {
					// Ignored notifications.
				} break;
			}
		}

		static void dependency_deleted(const RID &p_dependency, DependencyTracker *tracker) {
			Instance *instance = (Instance *)tracker->userdata;

			if (p_dependency == instance->base) {
				singleton->instance_set_base(instance->self, RID());
			} else if (p_dependency == instance->skeleton) {
				singleton->instance_attach_skeleton(instance->self, RID());
			} else {
				// It's possible the same material is used in multiple slots,
				// so we check whether we need to clear them all.
				if (p_dependency == instance->material_override) {
					singleton->instance_geometry_set_material_override(instance->self, RID());
				}
				if (p_dependency == instance->material_overlay) {
					singleton->instance_geometry_set_material_overlay(instance->self, RID());
				}
				if (p_dependency == instance->color_material || p_dependency == instance->pick_material) {
					singleton->instance_geometry_set_color_material(instance->self, RID());
				}
				for (int i = 0; i < instance->materials.size(); i++) {
					if (p_dependency == instance->materials[i]) {
						singleton->instance_set_surface_override_material(instance->self, i, RID());
					}
				}
				if (instance->base_type == RSE::INSTANCE_PARTICLES) {
					RID particle_material = RSG::particles_storage->particles_get_process_material(instance->base);
					if (p_dependency == particle_material) {
						RSG::particles_storage->particles_set_process_material(instance->base, RID());
					}
				}

				// Even if no change is made we still need to call `_instance_queue_update`.
				// This dependency could also be a result of the freed material being used
				// by the mesh this mesh instance uses.
				singleton->_instance_queue_update(instance, false, true);
			}
		}

		Instance() :
				scenario_item(this),
				update_item(this) {
			base_type = RSE::INSTANCE_NONE;
			cast_shadows = RSE::SHADOW_CASTING_SETTING_ON;
			receive_shadows = true;
			visible = true;
			layer_mask = 1;
			baked_light = true;
			dynamic_gi = false;
			redraw_if_visible = false;

			lightmap_slice_index = 0;
			lightmap = nullptr;
			lightmap_cull_index = 0;
			lod_bias = 1.0;
			ignore_occlusion_culling = false;
			ignore_all_culling = false;

			scenario = nullptr;

			update_aabb = false;
			update_dependencies = false;

			extra_margin = 0;

			visible = true;

			visibility_range_begin = 0;
			visibility_range_end = 0;
			visibility_range_begin_margin = 0;
			visibility_range_end_margin = 0;

			last_frame_pass = 0;
			version = 1;
			base_data = nullptr;

			custom_aabb = nullptr;

			array_index = -1;

			dependency_tracker.userdata = this;
			dependency_tracker.changed_callback = dependency_changed;
			dependency_tracker.deleted_callback = dependency_deleted;
		}

		~Instance() {
			if (base_data) {
				memdelete(base_data);
			}
			if (custom_aabb) {
				memdelete(custom_aabb);
			}
		}
	};

	mutable SelfList<Instance>::List _instance_update_list;

	// Where each MultiMesh is drawn, for the poses of animated ones (_update_crowd_views()).
	HashMap<RID, HashSet<Instance *>> multimesh_instances;
	void _update_crowd_views() const;
	static Projection _get_camera_projection(const Camera *p_camera, const Size2 &p_viewport_size);
	enum UpdateCause {
		UPDATE_CAUSE_ANY = 1,
		UPDATE_CAUSE_POSE = 2, // bone poses alone: within the motion bound they move no cached shadow
		UPDATE_CAUSE_COLOR_MATERIAL = 4, // instance_geometry_set_color_material(): no shadow draws it
	};
	void _instance_queue_update(Instance *p_instance, bool p_update_aabb, bool p_update_dependencies = false, UpdateCause p_cause = UPDATE_CAUSE_ANY) const;
	_FORCE_INLINE_ static bool _pose_sway(const Instance *p_instance) { return p_instance->pose_records && p_instance->vertex_motion_bound >= 0.0f; }

	struct InstanceGeometryData : public InstanceBaseData {
		RenderGeometryInstance *geometry_instance = nullptr;
		HashSet<Instance *> lights;
		bool can_cast_shadows;
		bool material_is_animated;
		bool shadow_follows_camera = false; // material_shadow_follows_camera() of any of its materials
		uint32_t projector_count = 0;
		uint32_t softshadow_count = 0;

		HashSet<Instance *> decals;
		HashSet<Instance *> reflection_probes;
		HashSet<Instance *> voxel_gi_instances;
		HashSet<Instance *> lightmap_captures;

		InstanceGeometryData() {
			can_cast_shadows = true;
			material_is_animated = true;
		}
	};

	struct InstanceReflectionProbeData : public InstanceBaseData {
		Instance *owner = nullptr;

		HashSet<Instance *> geometries;

		RID instance;
		SelfList<InstanceReflectionProbeData> update_list;

		int render_step;
		uint32_t slice_turn = 0; // UPDATE_ALWAYS time-sliced: the next entry of slice_faces to render.
		uint32_t slice_faces[6] = {}; // The faces of each turn, a bit each.
		uint32_t face_objects[6] = {}; // What each face held when it was last rendered.
		int slice_atlas_index = -1; // The atlas slot its faces were last rendered for (-1: render all six).
		uint64_t slice_pass = 0; // render_probes() pass that last rendered it.

		InstanceReflectionProbeData() :
				update_list(this) {
			render_step = -1;
		}
	};

	struct InstanceDecalData : public InstanceBaseData {
		Instance *owner = nullptr;
		RID instance;
		uint32_t cull_mask = 0xFFFFFFFF;

		HashSet<Instance *> geometries;

		InstanceDecalData() {
		}
	};

	SelfList<InstanceReflectionProbeData>::List reflection_probe_render_list;

	struct InstanceParticlesCollisionData : public InstanceBaseData {
		RID instance;
		uint32_t cull_mask = 0xFFFFFFFF;

		// A height field: what its last update saw, and whether its layer of still geometry holds that
		// (render_particle_colliders()).
		struct HeightfieldView {
			Transform3D transform;
			AABB aabb;
			uint64_t still_signature = 0;

			bool operator==(const HeightfieldView &p_other) const {
				return transform == p_other.transform && aabb == p_other.aabb && still_signature == p_other.still_signature;
			}
		};
		HeightfieldView heightfield_view;
		bool heightfield_still_valid = false;
		bool heightfield_had_moving = false; // The field holds more than the still layer.
		bool heightfield_stood = false; // The still layer served more than the update that drew it.
		// What the still layer holds, by instance.
		struct HeightfieldHeld {
			uint64_t version = 0;
			uint64_t seen = 0; // The last update (heightfield_updates) that met it as it is in the layer.
			bool tile = false; // A MultiMesh: plants and stones, which come, go and refill as the camera walks.
		};
		HashMap<RID, HeightfieldHeld> heightfield_held;
		uint64_t heightfield_layer_frame = 0; // When it was drawn.
		uint64_t heightfield_updates = 0;
	};

	struct InstanceFogVolumeData : public InstanceBaseData {
		RID instance;
		bool is_global;
	};

	struct InstanceVisibilityNotifierData : public InstanceBaseData {
		bool just_visible = false;
		uint64_t visible_in_frame = 0;
		RID base;
		SelfList<InstanceVisibilityNotifierData> list_element;
		InstanceVisibilityNotifierData() :
				list_element(this) {}
	};

	SpinLock visible_notifier_list_lock;
	SelfList<InstanceVisibilityNotifierData>::List visible_notifier_list;

	struct InstanceLightData : public InstanceBaseData {
		RID instance;
		uint64_t last_version;
		List<Instance *>::Element *D; // directional light in scenario

		bool uses_projector = false;
		bool uses_softshadow = false;
		bool shadow_budget_kept = false; // held a shadow under the budget last frame (hysteresis)

		HashSet<Instance *> geometries;
		// Rigid shadow reuse (positional_shadow/rigid_motion_reuse): each caster's transform in this light's space,
		// kept while the pair lasts. A caster moved relative to the light counts among its moving casters for
		// SHADOW_MOVING_FRAMES after; one that slid along with it stays among the still ones.
		struct RigidRelation {
			// As drawn into the still casters' part, or as at its last move relative to the light since.
			Transform3D relation;
			// This frame's (a cube's faces and a second camera meet the caster again in the same frame).
			Transform3D seen;
			uint64_t moved_frame = UINT64_MAX; // never
			uint64_t seen_frame = UINT64_MAX;
			uint64_t seen_pass = 0; // the shadow update that last met it (a cube meets it once per face it is in)
			bool seen_moving = false;
		};
		HashMap<Instance *, RigidRelation> rigid_relations;
		// Moved since its shadow was last drawn: its matrices are stale, so it is not held back by moving_caster_update.
		bool moved_since_drawn = false;

		Instance *baked_light = nullptr;

		RSE::LightBakeMode bake_mode;
		uint32_t max_sdfgi_cascade = 2;
		uint32_t cull_mask = 0xFFFFFFFF;

	private:
		// Instead of a single dirty flag, we maintain a count
		// so that we can detect lights that are being made dirty
		// each frame, and switch on tighter caster culling.
		int32_t shadow_dirty_count;

		uint32_t light_update_frame_id;
		bool light_intersects_multiple_cameras;
		uint32_t light_intersects_multiple_cameras_timeout_frame_id;

	public:
		bool is_shadow_dirty() const { return shadow_dirty_count != 0; }
		void make_shadow_dirty() {
			shadow_dirty_count = light_intersects_multiple_cameras ? 1 : 2;
			static_shadow_dirty = true;
			for (ShadowView *view : shadow_views) {
				if (view) {
					view->static_dirty = true;
				}
			}
		}
		// Only a moving caster changed: the still casters' part of the shadow holds.
		void make_shadow_dirty_moving() { shadow_dirty_count = light_intersects_multiple_cameras ? 1 : 2; }
		// The still casters' part must be drawn again (they or the light changed).
		bool static_shadow_dirty = true;
		// The still casters whose records pick their own form by distance (MultiMesh visibility ranges), as last drawn;
		// what the still part holds of them (_lamp_record_signature()); and what each viewport's shadow map does, which is
		// drawn again when its camera changes that.
		AHashMap<const Instance *, InstanceVisibilityData> record_casters;
		uint32_t record_signature = 0;
		struct RecordView {
			Vector3 eye;
			bool ranges = false;
			uint32_t signature = 0;
			uint64_t frame = 0;
		};
		HashMap<RID, RecordView> record_views;
		// The set of moving casters last drawn: when one stops (or starts), the still part changes.
		uint64_t moving_signature = 0;
		// The set of still casters last drawn (rigid reuse): a still part is kept while it is the same.
		uint64_t still_signature = 0;
		// The light's direction last frame, and its turn since (sine of the angle, and the axis), for building
		// cached cascades ahead (cached_sun_turn_spread_frames).
		Vector3 turn_prev_z;
		Vector3 turn_axis;
		real_t turn_rate = 0.0;
		uint64_t turn_frame = UINT64_MAX;
		// What a directional light keeps for a view (a slot of ShadowViewSlots) between frames: each view's cascades follow its
		// own camera and lie in its own atlas.
		struct ShadowView {
			// The still casters' part must be drawn again (they or the light changed).
			bool static_dirty = true;
			// The cascades as last drawn, kept for a frame that does not redraw the far ones: the frame, the camera and
			// the light's direction they were drawn for.
			struct KeptCascade {
				Projection projection;
				Transform3D transform;
				real_t zfar = 0;
				real_t split = 0;
				real_t shadow_texel_size = 0;
				real_t bias_scale = 0;
				real_t range_begin = 0;
				Vector2 uv_scale;
				uint64_t frame = 0;
				Vector3 camera;
				Basis camera_basis;
				Projection camera_projection;
				real_t turn = 0; // How far the camera may turn and the cascade still be kept.
				real_t move = 0; // The same for its moves, in metres.
				bool masked = false; // Drawn without the casters its view's receivers don't need; another view may need them.
				Vector3 direction;
				// What its rectangle in the atlas follows from: another size, place among the lights or number of splits loses it.
				real_t texture_size = 0;
				uint32_t light_count = 0; // 0: the atlas does not hold it.
				int light_index = 0;
				int splits = 0;
				bool redraw = false; // Something in it started to move: drawn again next frame, without it.
				bool movers_saved = false; // The copy without what moves is made.
				bool movers_drawn = false; // The atlas holds what moved last frame.
			} kept_cascades[4];
			// The last draw into the view's atlas this light took part in, and the viewport it was for.
			uint64_t atlas_draw = 0;
			RID atlas_viewport;
			uint32_t holder = 0; // Whoever held the slot before (ShadowViewSlots::get_holders) left it other layers.
			// The camera of the last frame that set up the cascades, whichever it drew.
			uint64_t kept_view_frame = 0;
			Basis kept_view_basis;
			Vector3 kept_view_origin;
			// A cascade kept in two parts (near_cascades_cached, far_cascades_cached; docs/ideas/shadow-caching.md): its
			// still casters' layer as last drawn. The window moves by whole texels, so the layer scrolls with it and only
			// the pages newly exposed or whose still casters changed are drawn again.
			struct CachedCascade {
				bool valid = false;
				// What the whole layer depends on: the window's size and depth range, the light's axes it was drawn
				// with (held while the light turns less than cached_sun_turn_texels), its step on the depth grid, the
				// layer's size in texels and the light's face culling.
				Projection projection;
				Basis basis;
				int64_t depth_step = 0;
				Size2i size;
				bool reverse_cull = false;
				// The window's lower corner in texels of the light's plane, and the texture of the light's pool that holds it.
				int64_t origin_x = 0;
				int64_t origin_y = 0;
				int layer = 0;
				// The still casters' signature per page, over the pages from page_x, page_y (page_w by page_h).
				int64_t page_x = 0;
				int64_t page_y = 0;
				int page_w = 0;
				int page_h = 0;
				LocalVector<uint64_t> pages;
				// The angle the light may turn before the layer follows it, as last worked out for this cascade.
				real_t hold = 0.0;
				// A layer being made a band at a time for the light's new axes (cached_sun_turn_spread_frames) in
				// `build_layer` (-1: none): its window, depth step and projection, the bands drawn so far, and the
				// still casters' signature per page as each band was drawn. It replaces the layer above once done.
				int build_layer = -1;
				int build_band = 0;
				int build_bands = 0;
				int build_row = 0;
				Basis build_basis;
				Projection build_projection;
				Transform3D build_transform;
				int64_t build_depth_step = 0;
				int64_t build_unit_x = 0;
				int64_t build_unit_y = 0;
				int64_t build_units = 0;
				double build_unit = 0.0;
				Size2i build_size;
				LocalVector<uint64_t> build_pages;
			} cached_cascades[4];
		};
		ShadowView *shadow_views[ShadowViewSlots::MAX] = {}; // Made as the light is first drawn for that view.

		void detect_light_intersects_multiple_cameras(uint32_t p_frame_id) {
			// We need to detect the case where shadow updates are occurring
			// more than once per frame. In this case, we need to turn off
			// tighter caster culling, so situation reverts to one full shadow update
			// per frame (light_intersects_multiple_cameras is set).
			if (p_frame_id == light_update_frame_id) {
				light_intersects_multiple_cameras = true;
				light_intersects_multiple_cameras_timeout_frame_id = p_frame_id + 60;
			} else {
				// When shadow_volume_intersects_multiple_cameras is set, we
				// want to detect the situation this is no longer the case, via a timeout.
				// The system can go back to tighter caster culling in this situation.
				// Having a long-ish timeout prevents rapid cycling.
				if (light_intersects_multiple_cameras && (p_frame_id >= light_intersects_multiple_cameras_timeout_frame_id)) {
					light_intersects_multiple_cameras = false;
					light_intersects_multiple_cameras_timeout_frame_id = UINT32_MAX;
				}
			}
			light_update_frame_id = p_frame_id;
		}

		void decrement_shadow_dirty() {
			shadow_dirty_count--;
			DEV_ASSERT(shadow_dirty_count >= 0);
		}

		// Shadow updates can either full (everything in the shadow volume)
		// or closely culled to the camera frustum.
		bool is_shadow_update_full() const { return shadow_dirty_count == 0; }

		InstanceLightData() {
			bake_mode = RSE::LIGHT_BAKE_DISABLED;
			D = nullptr;
			last_version = 0;
			baked_light = nullptr;

			shadow_dirty_count = 1;
			light_update_frame_id = UINT32_MAX;
			light_intersects_multiple_cameras_timeout_frame_id = UINT32_MAX;
			light_intersects_multiple_cameras = false;
		}
		~InstanceLightData() {
			for (ShadowView *view : shadow_views) {
				if (view) {
					memdelete(view);
				}
			}
		}
	};

	struct InstanceVoxelGIData : public InstanceBaseData {
		Instance *owner = nullptr;

		HashSet<Instance *> geometries;
		HashSet<Instance *> dynamic_geometries;

		HashSet<Instance *> lights;

		struct LightCache {
			RSE::LightType type;
			Transform3D transform;
			Color color;
			float energy;
			float intensity;
			float bake_energy;
			float radius;
			float attenuation;
			float spot_angle;
			float spot_attenuation;
			bool has_shadow;
			RSE::LightDirectionalSkyMode sky_mode;
			Vector2 area_size;
			bool area_normalize_energy;
			RID area_texture;
		};

		Vector<LightCache> light_cache;
		Vector<RID> light_instances;

		RID probe_instance;

		bool invalid;
		uint32_t base_version;

		SelfList<InstanceVoxelGIData> update_element;

		InstanceVoxelGIData() :
				update_element(this) {
			invalid = true;
			base_version = 0;
		}
	};

	SelfList<InstanceVoxelGIData>::List voxel_gi_update_list;

	struct InstanceLightmapData : public InstanceBaseData {
		RID instance;
		HashSet<Instance *> geometries;
		HashSet<Instance *> users;

		InstanceLightmapData() {
		}
	};

	// Pairing (lights with what they may light, probes with what they reflect, ...): two instances whose bounds meet hold an
	// InstancePair. What changes for an instance that moved is found by reading alone, so a frame's moved instances share
	// one pass over the settled trees, on several threads when they are many; only the pairs won and lost are then
	// written, in order, on one. This is how physics broad phases (Box2D 3, Box3D) update theirs.
	struct PairChange {
		Instance *instance = nullptr;
		Instance *other = nullptr;
		InstancePair *lost = nullptr; // Null: a pair won.
	};

	// The instances already paired with the one looked at, by array_index: those marked with its epoch.
	struct PairMarks {
		LocalVector<uint32_t> marks;
		uint32_t epoch = 0;
	};

	struct PairQuery {
		Instance *instance = nullptr;
		uint32_t mask = 0; // Base types it pairs with.
		DynamicBVH *bvh = nullptr;
		DynamicBVH *bvh2 = nullptr; // Some look in two.
		const PairMarks *marks = nullptr;
		LocalVector<PairChange> *changes = nullptr;

		// Two instances of one batch are paired by the light, probe or decal of them: both would find the same pair.
		_FORCE_INLINE_ bool left_to_other(const Instance *p_other) const {
			return instance->pair_batched && p_other->pair_batched && ((1 << instance->base_type) & RSE::INSTANCE_GEOMETRY_MASK);
		}
		_FORCE_INLINE_ bool meets(const Instance *p_other) const {
			return (mask & (1 << p_other->base_type)) && instance->transformed_aabb.intersects(p_other->transformed_aabb);
		}
		_FORCE_INLINE_ bool operator()(void *p_data) {
			Instance *other = (Instance *)p_data;
			// The tree's boxes are coarser than the bounds.
			if (instance != other && !left_to_other(other) && meets(other) && marks->marks[other->array_index] != marks->epoch) {
				changes->push_back({ instance, other, nullptr });
			}
			return false;
		}
	};

	struct PairChunk {
		uint32_t from = 0;
		uint32_t to = 0;
		LocalVector<PairChange> changes;
	};

	mutable bool pair_batching = false; // update_dirty_instances() collects what to pair in pair_pending.
	mutable LocalVector<Instance *> pair_pending;
	// The instances queued for an update, taken together: those that only moved are updated on every thread.
	struct MovedInstance {
		Instance *instance = nullptr;
		AABB bvh_aabb;
		bool whole = false; // Not such a one: _update_dirty_instance() does it.
		bool leaf = false; // Its leaf in the tree has to move to bvh_aabb.
		bool pair = false; // To add to pair_pending.
	};
	struct MovedChunk {
		LocalVector<InstanceLightData *> lights; // whose shadows its instances changed
	};
	static constexpr uint32_t MOVED_CHUNK = 64;
	mutable LocalVector<MovedInstance> moved_instances; // Kept between frames for their memory.
	mutable LocalVector<MovedChunk> moved_chunks;
	mutable LocalVector<PairChunk> pair_chunks;
	mutable LocalVector<PairMarks> pair_marks; // One per worker thread, and the calling thread's last.
	mutable LocalVector<PairChange> pair_changes;

	void _find_pair_changes(Instance *p_instance, PairMarks &r_marks, LocalVector<PairChange> &r_changes) const;
	void _apply_pair_changes(const LocalVector<PairChange> &p_changes) const;
	void _find_pair_changes_threaded(uint32_t p_chunk, void *p_userdata);
	void _pair_pending() const;
	void _validate_pairs(const Instance *p_instance) const;

	mutable HashSet<Instance *> heightfield_particle_colliders_update_list;

	PagedArrayPool<Instance *> instance_cull_page_pool;
	PagedArrayPool<RenderGeometryInstance *> geometry_instance_cull_page_pool;
	PagedArrayPool<RID> rid_cull_page_pool;

	PagedArray<Instance *> instance_cull_result;
	PagedArray<Instance *> instance_shadow_cull_result;
	PagedArray<RenderGeometryInstance *> heightfield_moving_instances;

	// A caster into a directional cascade held back until the receiver mask is built (_cull_hidden_shadow_casters).
	struct ShadowCasterCandidate {
		RenderGeometryInstance *geometry = nullptr;
		AABB aabb;
	};

	struct ShadowStillCaster {
		RenderGeometryInstance *geometry = nullptr;
		AABB aabb;
		uint64_t signature = 0;
	};

	struct InstanceCullResult {
		PagedArray<RenderGeometryInstance *> geometry_instances;
		// The bounds of what the camera sees, the receivers for the directional shadows' caster culling.
		LocalVector<AABB> shadow_receivers;
		LocalVector<AABB> kept_shadow_receivers; // The same for cascades kept for later frames (Cull::kept_receiver_grow).
		PagedArray<Instance *> lights;
		PagedArray<RID> light_instances;
		PagedArray<RID> lightmaps;
		PagedArray<RID> reflections;
		PagedArray<RID> decals;
		PagedArray<RID> voxel_gi_instances;
		PagedArray<RID> mesh_instances;
		PagedArray<RID> fog_volumes;

		// RT-extra: instances/lights/decals inside the camera AABB but outside the view frustum.
		// Used for path tracing TLAS and light gathering only (not rasterized).
		PagedArray<RenderGeometryInstance *> rt_geometry_instances;
		PagedArray<RID> rt_light_instances;
		PagedArray<RID> rt_decal_instances;

		struct DirectionalShadow {
			PagedArray<RenderGeometryInstance *> cascade_geometry_instances[RendererSceneRender::MAX_DIRECTIONAL_LIGHT_CASCADES];
			// A cached cascade's moving casters, and its still ones with their bounds and signature (instance and
			// update version), for the pages they cover.
			PagedArray<RenderGeometryInstance *> cascade_dynamic_instances[RendererSceneRender::MAX_DIRECTIONAL_LIGHT_CASCADES];
			LocalVector<ShadowStillCaster> cascade_still_casters[RendererSceneRender::MAX_DIRECTIONAL_LIGHT_CASCADES];
			// A masked cascade's casters, kept only where their shadow can land on a receiver the camera sees.
			LocalVector<ShadowCasterCandidate> cascade_candidates[RendererSceneRender::MAX_DIRECTIONAL_LIGHT_CASCADES];
			LocalVector<ShadowCasterCandidate> cascade_mover_candidates[RendererSceneRender::MAX_DIRECTIONAL_LIGHT_CASCADES]; // The same for cascade_mover_instances.
			// A kept cascade's casters that go places, drawn into it every frame, and whether one of them started to since
			// the cascade was drawn (which then still shows it where it stood).
			PagedArray<RenderGeometryInstance *> cascade_mover_instances[RendererSceneRender::MAX_DIRECTIONAL_LIGHT_CASCADES];
			bool cascade_mover_started[RendererSceneRender::MAX_DIRECTIONAL_LIGHT_CASCADES] = {};
		} directional_shadows[RendererSceneRender::MAX_DIRECTIONAL_LIGHTS];

		PagedArray<RenderGeometryInstance *> sdfgi_region_geometry_instances[SDFGI_MAX_CASCADES * SDFGI_MAX_REGIONS_PER_CASCADE];
		PagedArray<RID> sdfgi_cascade_lights[SDFGI_MAX_CASCADES];

		void clear() {
			geometry_instances.clear();
			lights.clear();
			light_instances.clear();
			lightmaps.clear();
			reflections.clear();
			decals.clear();
			voxel_gi_instances.clear();
			mesh_instances.clear();
			fog_volumes.clear();
			rt_geometry_instances.clear();
			rt_light_instances.clear();
			rt_decal_instances.clear();
			shadow_receivers.clear();
			kept_shadow_receivers.clear();
			for (int i = 0; i < RendererSceneRender::MAX_DIRECTIONAL_LIGHTS; i++) {
				for (int j = 0; j < RendererSceneRender::MAX_DIRECTIONAL_LIGHT_CASCADES; j++) {
					directional_shadows[i].cascade_candidates[j].clear();
					directional_shadows[i].cascade_mover_candidates[j].clear();
					directional_shadows[i].cascade_mover_instances[j].clear();
					directional_shadows[i].cascade_mover_started[j] = false;
					directional_shadows[i].cascade_geometry_instances[j].clear();
					directional_shadows[i].cascade_dynamic_instances[j].clear();
					directional_shadows[i].cascade_still_casters[j].clear();
				}
			}

			for (int i = 0; i < SDFGI_MAX_CASCADES * SDFGI_MAX_REGIONS_PER_CASCADE; i++) {
				sdfgi_region_geometry_instances[i].clear();
			}

			for (int i = 0; i < SDFGI_MAX_CASCADES; i++) {
				sdfgi_cascade_lights[i].clear();
			}
		}

		void reset() {
			geometry_instances.reset();
			lights.reset();
			light_instances.reset();
			lightmaps.reset();
			reflections.reset();
			decals.reset();
			voxel_gi_instances.reset();
			mesh_instances.reset();
			fog_volumes.reset();
			rt_geometry_instances.reset();
			rt_light_instances.reset();
			rt_decal_instances.reset();
			shadow_receivers.reset();
			kept_shadow_receivers.reset();
			for (int i = 0; i < RendererSceneRender::MAX_DIRECTIONAL_LIGHTS; i++) {
				for (int j = 0; j < RendererSceneRender::MAX_DIRECTIONAL_LIGHT_CASCADES; j++) {
					directional_shadows[i].cascade_candidates[j].reset();
					directional_shadows[i].cascade_mover_candidates[j].reset();
					directional_shadows[i].cascade_mover_instances[j].reset();
					directional_shadows[i].cascade_geometry_instances[j].reset();
					directional_shadows[i].cascade_dynamic_instances[j].reset();
					directional_shadows[i].cascade_still_casters[j].reset();
				}
			}

			for (int i = 0; i < SDFGI_MAX_CASCADES * SDFGI_MAX_REGIONS_PER_CASCADE; i++) {
				sdfgi_region_geometry_instances[i].reset();
			}

			for (int i = 0; i < SDFGI_MAX_CASCADES; i++) {
				sdfgi_cascade_lights[i].reset();
			}
		}

		void append_from(InstanceCullResult &p_cull_result) {
			geometry_instances.merge_unordered(p_cull_result.geometry_instances);
			lights.merge_unordered(p_cull_result.lights);
			light_instances.merge_unordered(p_cull_result.light_instances);
			lightmaps.merge_unordered(p_cull_result.lightmaps);
			reflections.merge_unordered(p_cull_result.reflections);
			decals.merge_unordered(p_cull_result.decals);
			voxel_gi_instances.merge_unordered(p_cull_result.voxel_gi_instances);
			mesh_instances.merge_unordered(p_cull_result.mesh_instances);
			fog_volumes.merge_unordered(p_cull_result.fog_volumes);
			rt_geometry_instances.merge_unordered(p_cull_result.rt_geometry_instances);
			rt_light_instances.merge_unordered(p_cull_result.rt_light_instances);
			rt_decal_instances.merge_unordered(p_cull_result.rt_decal_instances);
			for (const AABB &aabb : p_cull_result.kept_shadow_receivers) {
				kept_shadow_receivers.push_back(aabb);
			}
			for (const AABB &aabb : p_cull_result.shadow_receivers) {
				shadow_receivers.push_back(aabb);
			}

			for (int i = 0; i < RendererSceneRender::MAX_DIRECTIONAL_LIGHTS; i++) {
				for (int j = 0; j < RendererSceneRender::MAX_DIRECTIONAL_LIGHT_CASCADES; j++) {
					directional_shadows[i].cascade_geometry_instances[j].merge_unordered(p_cull_result.directional_shadows[i].cascade_geometry_instances[j]);
					directional_shadows[i].cascade_dynamic_instances[j].merge_unordered(p_cull_result.directional_shadows[i].cascade_dynamic_instances[j]);
					directional_shadows[i].cascade_mover_instances[j].merge_unordered(p_cull_result.directional_shadows[i].cascade_mover_instances[j]);
					directional_shadows[i].cascade_mover_started[j] |= p_cull_result.directional_shadows[i].cascade_mover_started[j];
					for (const ShadowStillCaster &c : p_cull_result.directional_shadows[i].cascade_still_casters[j]) {
						directional_shadows[i].cascade_still_casters[j].push_back(c);
					}
					for (const ShadowCasterCandidate &c : p_cull_result.directional_shadows[i].cascade_candidates[j]) {
						directional_shadows[i].cascade_candidates[j].push_back(c);
					}
					for (const ShadowCasterCandidate &c : p_cull_result.directional_shadows[i].cascade_mover_candidates[j]) {
						directional_shadows[i].cascade_mover_candidates[j].push_back(c);
					}
				}
			}

			for (int i = 0; i < SDFGI_MAX_CASCADES * SDFGI_MAX_REGIONS_PER_CASCADE; i++) {
				sdfgi_region_geometry_instances[i].merge_unordered(p_cull_result.sdfgi_region_geometry_instances[i]);
			}

			for (int i = 0; i < SDFGI_MAX_CASCADES; i++) {
				sdfgi_cascade_lights[i].merge_unordered(p_cull_result.sdfgi_cascade_lights[i]);
			}
		}

		void init(PagedArrayPool<RID> *p_rid_pool, PagedArrayPool<RenderGeometryInstance *> *p_geometry_instance_pool, PagedArrayPool<Instance *> *p_instance_pool) {
			geometry_instances.set_page_pool(p_geometry_instance_pool);
			light_instances.set_page_pool(p_rid_pool);
			lights.set_page_pool(p_instance_pool);
			lightmaps.set_page_pool(p_rid_pool);
			reflections.set_page_pool(p_rid_pool);
			decals.set_page_pool(p_rid_pool);
			voxel_gi_instances.set_page_pool(p_rid_pool);
			mesh_instances.set_page_pool(p_rid_pool);
			fog_volumes.set_page_pool(p_rid_pool);
			rt_geometry_instances.set_page_pool(p_geometry_instance_pool);
			rt_light_instances.set_page_pool(p_rid_pool);
			rt_decal_instances.set_page_pool(p_rid_pool);
			for (int i = 0; i < RendererSceneRender::MAX_DIRECTIONAL_LIGHTS; i++) {
				for (int j = 0; j < RendererSceneRender::MAX_DIRECTIONAL_LIGHT_CASCADES; j++) {
					directional_shadows[i].cascade_geometry_instances[j].set_page_pool(p_geometry_instance_pool);
					directional_shadows[i].cascade_dynamic_instances[j].set_page_pool(p_geometry_instance_pool);
					directional_shadows[i].cascade_mover_instances[j].set_page_pool(p_geometry_instance_pool);
				}
			}

			for (int i = 0; i < SDFGI_MAX_CASCADES * SDFGI_MAX_REGIONS_PER_CASCADE; i++) {
				sdfgi_region_geometry_instances[i].set_page_pool(p_geometry_instance_pool);
			}

			for (int i = 0; i < SDFGI_MAX_CASCADES; i++) {
				sdfgi_cascade_lights[i].set_page_pool(p_rid_pool);
			}
		}
	};

	InstanceCullResult scene_cull_result;
	LocalVector<InstanceCullResult> scene_cull_result_threads;

	RendererSceneRender::RenderShadowData render_shadow_data[MAX_UPDATE_SHADOWS];
	// Whose turn it is among the first sun's kept cascades, by what each costs on the GPU: of each viewport with an atlas of its
	// own. Those that share one keep nothing.
	struct MeasuredTurns {
		ShadowTurns turns;
		RID viewport;
		RID light;
		uint64_t frame = 0; // The last drawn by them.
		bool on = false;
	} measured_turns[ShadowViewSlots::MAX];
	bool _shadow_turns_measured() const;
	ShadowViewSlots shadow_view_slots; // Which of the directional lights' atlases each viewport draws into.
	int shadow_view_slot = ShadowViewSlots::SHARED; // The one of the view being drawn.
	void _release_idle_shadow_views();
	// How long a caster stays among a shadow's moving casters after it last changed.
	static constexpr uint64_t SHADOW_MOVING_FRAMES = 90;
	// A caster goes places, for the cascades kept between frames, while it moved within so many frames of the last draw (one
	// moved by physics may stand still for a few frames at a high frame rate).
	static constexpr uint64_t SHADOW_MOVER_FRAMES = 8;
	// The far cascades are kept for four frames only while those take no longer than this, in seconds.
	static constexpr double KEPT_CASCADE_TIME = 0.07;
	// How far (metres) and how much (radians) the camera may move and turn between the frame a cascade culled to its
	// receivers is drawn for and the next, for which it is kept (far_cascades_every_other_frame). The turn is one degree,
	// or while the camera turns KEPT_CASCADE_TURN_AHEAD times what it turned in the last frame, up to eight degrees. The move
	// grows in the same way with masks from the culling (Cull::receiver_mask_boxes). No kept cascade outlasts the longest one.
	static constexpr real_t KEPT_CASCADE_MOVE = 0.25;
	static constexpr real_t KEPT_CASCADE_MOVE_MAX = 2.0;
	static constexpr real_t KEPT_CASCADE_TURN = 0.0174533;
	static constexpr real_t KEPT_CASCADE_TURN_MAX = 0.139626;
	static constexpr real_t KEPT_CASCADE_TURN_AHEAD = 1.5;
	// How long after entering a scenario an instance's updates are its placing, not moves.
	static constexpr uint64_t SHADOW_PLACED_FRAMES = 10;
	// Lamps nearer than this redraw their movers' shadow every frame; further, every 2nd to 4th.
	static constexpr real_t SHADOW_NEAR_M = 30.0;
	static bool _shadow_caster_moving(const Instance *p_instance, uint64_t p_frame, real_t p_texel_size = 0.0);
	static bool _shadow_caster_goes_places(const Instance *p_instance, uint64_t p_since);
	bool _heightfield_caster_moving(const Instance *p_instance, uint64_t p_frame) const;
	static constexpr uint64_t HEIGHTFIELD_LAYER_FRAMES = 30;
	bool _heightfield_layer_serves(InstanceParticlesCollisionData *p_collision, const InstanceParticlesCollisionData::HeightfieldView &p_view, const LocalVector<const Instance *> &p_still, uint64_t p_frame);
	// Rigid shadow reuse (docs/ideas/rigid-shadow-reuse.md): one positional light's shadow update, telling its casters
	// apart by their transform relative to it.
	struct RigidShadowPass {
		InstanceLightData *light = nullptr;
		Transform3D to_light; // world to the light's space (the space its shadow map is drawn in)
		Vector3 light_origin;
		real_t texel_per_m = 0.0; // a shadow texel's size per metre from the light
		real_t z_near = 0.0;
		uint64_t frame = 0;
		uint64_t light_moved_frame = 0;
		uint64_t pass = 0; // this update's number (two cameras may update a light in one frame)
		uint64_t still_signature = 0;
	};
	uint64_t rigid_shadow_passes = 0;
	// Small moving casters left out of a positional shadow (positional_shadow/moving_caster_min_screen_radius):
	// the camera this update's shadows are for, set before the lamps are looked through.
	struct SmallCasterCull {
		real_t min_radius = 0.0; // of the screen; 0: off
		Vector3 eye;
		real_t screen_multiple = 0.0;
		bool orthogonal = false;
	} small_caster_cull;
	bool _small_moving_caster(const Instance *p_instance) const;
	static bool _rigid_reuse_enabled();
	bool _rigid_shadow_pass_begin(RigidShadowPass &r_pass, Instance *p_light_instance, const Transform3D &p_light_transform, RID p_shadow_atlas, real_t p_texel_per_uv, real_t p_z_near);
	static bool _rigid_caster_moving(RigidShadowPass &p_pass, Instance *p_instance, bool &r_first_in_pass);
	static void _rigid_shadow_pass_end(RigidShadowPass &p_pass, bool p_static_redraw);
	void _shadow_caster_push(RendererSceneRender::RenderShadowData &p_shadow_data, Instance *p_instance, InstanceLightData *r_light, uint64_t &r_moving_signature, RigidShadowPass *p_rigid = nullptr);
	bool _static_shadow_changed(InstanceLightData *p_light, uint64_t p_moving_signature, const RigidShadowPass *p_rigid) const;
	uint32_t max_shadows_used = 0;
	// Whether the renderer keeps the still casters' part of a positional shadow: read once a frame, before the lamps are
	// looked through (on Mobile a project setting, behind a lock every caster would take).
	bool positional_shadows_cached = false;
	// A lamp drawn this frame: its casters are looked for on any thread, the rest is done in the lamps' order.
	struct LampShadowJob {
		Instance *instance = nullptr;
		Transform3D transform;
		Projection projection; // what its casters are looked for in
		Projection shadow_projection; // what they are drawn with (shadow_atlas_get_spot_near())
		RigidShadowPass rigid_pass;
		real_t radius = 0.0;
		uint32_t caster_mask = 0;
		uint32_t faces = 1; // 6: an omni light's cube
		uint32_t first_pass = 0; // in render_shadow_data
		uint64_t moving_signature = 0;
		bool rigid = false; // rigid_pass is in use
		bool animated_material_found = false;
		LocalVector<RID> mesh_instances; // its skinned and morphed casters, brought up to date before the passes
	};
	struct LampCasterQuery {
		Scenario *scenario = nullptr;
		uint32_t visible_layers = 0;
	};
	LocalVector<LampShadowJob> lamp_shadow_jobs; // Kept between frames for their memory.
	uint32_t lamp_shadow_job_count = 0;
	bool _lamp_shadow_begin(Instance *p_instance, RID p_shadow_atlas, bool &r_full);
	static Transform3D _lamp_face_transform(const LampShadowJob &p_job, uint32_t p_face);
	void _find_lamp_casters(uint32_t p_job, const LampCasterQuery *p_query);
	void _update_lamp_shadows(Scenario *p_scenario, uint32_t p_visible_layers, RID p_viewport);

	RendererSceneRender::RenderSDFGIData render_sdfgi_data[SDFGI_MAX_CASCADES * SDFGI_MAX_REGIONS_PER_CASCADE];
	RendererSceneRender::RenderSDFGIUpdateData sdfgi_update_data;

	uint32_t thread_cull_threshold = 200;

	mutable RID_Owner<Instance, true> instance_owner{ 65536, 4194304 };

	uint32_t geometry_instance_pair_mask = 0; // used in traditional forward, unnecessary on clustered

	LocalVector<Vector2> camera_jitter_array;
	RenderingLightCuller *light_culler = nullptr;

	virtual RID instance_allocate();
	virtual void instance_initialize(RID p_rid);

	virtual void instance_set_base(RID p_instance, RID p_base);
	virtual void instance_set_scenario(RID p_instance, RID p_scenario);
	virtual void instance_set_layer_mask(RID p_instance, uint32_t p_mask);
	virtual void instance_set_pivot_data(RID p_instance, float p_sorting_offset, bool p_use_aabb_center);
	virtual void instance_set_transform(RID p_instance, const Transform3D &p_transform);
	virtual void instance_attach_object_instance_id(RID p_instance, ObjectID p_id);
	virtual void instance_set_blend_shape_weight(RID p_instance, int p_shape, float p_weight);
	virtual void instance_set_surface_override_material(RID p_instance, int p_surface, RID p_material);
	virtual void instance_set_visible(RID p_instance, bool p_visible);
	virtual void instance_geometry_set_transparency(RID p_instance, float p_transparency);

	virtual void instance_teleport(RID p_instance);

	virtual void instance_set_custom_aabb(RID p_instance, AABB p_aabb);

	virtual void instance_set_rt_procedural(RID p_instance, bool p_procedural, AABB p_aabb);
	virtual void instance_set_rt_procedural_bounds(RID p_instance, const PackedFloat32Array &p_aabb_data, bool p_expose_bounds);

	virtual void instance_attach_skeleton(RID p_instance, RID p_skeleton);

	virtual void instance_set_extra_visibility_margin(RID p_instance, real_t p_margin);

	virtual void instance_set_visibility_parent(RID p_instance, RID p_parent_instance);

	virtual void instance_set_ignore_culling(RID p_instance, bool p_enabled);

	bool _update_instance_visibility_depth(Instance *p_instance);
	void _update_instance_visibility_dependencies(Instance *p_instance) const;

	// don't use these in a game!
	virtual Vector<ObjectID> instances_cull_aabb(const AABB &p_aabb, RID p_scenario = RID()) const;
	virtual Vector<ObjectID> instances_cull_ray(const Vector3 &p_from, const Vector3 &p_to, RID p_scenario = RID()) const;
	virtual Vector<ObjectID> instances_cull_convex(const Vector<Plane> &p_convex, RID p_scenario = RID()) const;

	virtual void instance_geometry_set_flag(RID p_instance, RSE::InstanceFlags p_flags, bool p_enabled);
	virtual void instance_geometry_set_cast_shadows_setting(RID p_instance, RSE::ShadowCastingSetting p_shadow_casting_setting);
	virtual void instance_geometry_set_shadow_renderers(RID p_instance, BitField<RSE::ShadowRenderer> p_renderers);
	static bool _instance_casts_raster_shadow(const Instance *p_instance);
	void _instance_update_shadow_casting(Instance *p_instance);
	virtual void instance_geometry_set_rt_blas_update(RID p_instance, RSE::RTBlasUpdate p_update);
	virtual void instance_geometry_set_rt_travel(RID p_instance, double p_metres);
	virtual void instance_set_rt_rest_variants(RID p_instance, const TypedArray<RID> &p_variants);
	// Rest variant sets by key (hash of their RIDs), shared by every instance linked to the same variants.
	struct RTRestVariantSet {
		Vector<RID> variants;
		uint32_t refs = 0;
	};
	HashMap<uint64_t, RTRestVariantSet> rt_rest_variant_sets;
	HashMap<uint64_t, LocalVector<RenderGeometryInstance *>> rt_rest_variant_frame_sets; // Resolved per rendered view.
	void _rt_rest_variant_set_unref(uint64_t p_key);
	void _rt_resolve_rest_variant_sets(PagedArray<RenderGeometryInstance *> &r_rt_instances);
	virtual void instance_geometry_set_material_override(RID p_instance, RID p_material);
	virtual void instance_geometry_set_material_overlay(RID p_instance, RID p_material);
	virtual void instance_geometry_set_color_material(RID p_instance, RID p_material, RID p_pick_material = RID());

	virtual void instance_geometry_set_visibility_range(RID p_instance, float p_min, float p_max, float p_min_margin, float p_max_margin, RSE::VisibilityRangeFadeMode p_fade_mode);

	virtual void instance_geometry_set_lightmap(RID p_instance, RID p_lightmap, const Rect2 &p_lightmap_uv_scale, int p_slice_index);
	virtual void instance_geometry_set_lod_bias(RID p_instance, float p_lod_bias);
	virtual void instance_geometry_set_lod_record_scale(RID p_instance, float p_scale);
	virtual void instance_geometry_set_transmittance_shadow_density(RID p_instance, float p_density);
	// The instances with a transmittance shadow density (smoke casters), gathered per render (_gather_smoke_casters()).
	HashSet<Instance *> smoke_shadow_instances;
	LocalVector<RendererSceneRender::SmokeShadowCaster> smoke_shadow_casters;
	void _gather_smoke_casters(Scenario *p_scenario, uint32_t p_visible_layers);
	virtual void instance_geometry_set_motion_bound(RID p_instance, float p_metres);
	virtual void instance_geometry_bump_motion_version(RID p_instance);

	virtual void instance_geometry_set_shader_parameter(RID p_instance, const StringName &p_parameter, const Variant &p_value);
	virtual void instance_geometry_get_shader_parameter_list(RID p_instance, List<PropertyInfo> *p_parameters) const;
	virtual Variant instance_geometry_get_shader_parameter(RID p_instance, const StringName &p_parameter) const;
	virtual Variant instance_geometry_get_shader_parameter_default_value(RID p_instance, const StringName &p_parameter) const;

	virtual void mesh_generate_pipelines(RID p_mesh, bool p_background_compilation);

	/* MESH PARTS */

	HashMap<RID, Vector<RID>> mesh_parts; // Mesh -> MultiMeshes of its parts.
	HashMap<RID, RID> mesh_ray_planes; // Mesh -> the MultiMesh of its parts' far planes (mesh_set_parts_ray_planes).
	HashMap<RID, RID> mesh_ray_cards; // Mesh -> the MultiMesh of its parts' cards (mesh_set_parts_ray_cards).
	struct CrowdImpostor {
		RID cards;
		float pixels = -1.0f; // < 0: the project's.
		float height = 1.0f;
		bool fade = true;
		float distance = -1.0f; // As last worked out: the largest of its instances'. < 0: none are cards.
	};
	HashMap<RID, CrowdImpostor> crowd_impostors; // Animated MultiMesh -> its cards (multimesh_set_impostor()).
	bool _crowd_cards_used() const;
	void _update_crowd_cards();
	static void _set_visibility_ranges(const Instance *p_instance, InstanceVisibilityData &r_data);
	mutable LocalVector<RID> parts_refresh; // MultiMesh instances whose mesh changed: their parts are remade in update().
	void _instance_update_parts(Instance *p_instance);
	void _instance_part_follow(Instance *p_instance, RID p_part, RID p_base);
	void _instance_set_assembly_group(Instance *p_instance, uint32_t p_group);
	void _mesh_parts_changed(RID p_mesh);
	virtual void mesh_set_parts(RID p_mesh, const TypedArray<RID> &p_multimeshes);
	virtual void multimesh_set_impostor(RID p_multimesh, RID p_cards, const PackedInt32Array &p_clip_poses, float p_pixels, float p_height, bool p_fade);
	virtual float multimesh_get_impostor_distance(RID p_multimesh) const;
	virtual void multimesh_impostor_free(RID p_multimesh);
	virtual TypedArray<RID> mesh_get_parts(RID p_mesh) const;
	virtual void mesh_set_parts_thinning(RID p_mesh, float p_keep_per_level);
	virtual void mesh_set_part_thinning_error(RID p_mesh, float p_error);
	virtual void mesh_set_parts_ray_planes(RID p_mesh, RID p_planes, float p_error);
	virtual void mesh_set_parts_ray_cards(RID p_mesh, RID p_cards, float p_error);
	virtual void mesh_parts_free(RID p_mesh);
	virtual uint32_t get_pipeline_compilations(RSE::PipelineSource p_source);
	virtual BitField<RSE::RenderingNotReadyReason> get_not_ready_reasons();

	_FORCE_INLINE_ void _update_instance(Instance *p_instance) const;
	_FORCE_INLINE_ void _update_instance_aabb(Instance *p_instance) const;
	_FORCE_INLINE_ void _update_dirty_instance(Instance *p_instance) const;
	_FORCE_INLINE_ void _update_instance_lightmap_captures(Instance *p_instance) const;
	void _update_dirty_instance_list() const;
	void _update_moved_instances(uint32_t p_chunk, void *) const;
	static AABB _instance_bvh_aabb(const Instance *p_instance);
	void _unpair_instance(Instance *p_instance);

	void _light_instance_setup_directional_shadow(int p_shadow_index, uint32_t p_shadow_count, RID p_viewport, Instance *p_instance, const Transform3D p_cam_transform, const Projection &p_cam_projection, bool p_cam_orthogonal, bool p_cam_vaspect);

	bool _light_instance_update_shadow(Instance *p_instance, Scenario *p_scenario, uint32_t p_visible_layers);

	RID _render_get_environment(RID p_camera, RID p_scenario);
	void _set_undrawn_views();
	virtual bool camera_is_path_traced(RID p_camera, RID p_scenario) override {
		const RID env = _render_get_environment(p_camera, p_scenario);
		return env.is_valid() && scene_render->environment_get_pathtracing_enabled(env);
	}
	RID _render_get_compositor(RID p_camera, RID p_scenario);

	struct Cull {
		struct Shadow {
			RID light_instance;
			InstanceLightData *light_data = nullptr;
			InstanceLightData::ShadowView *view = nullptr; // What it keeps for the view being drawn.
			RID light_base;
			uint32_t caster_mask;
			struct Cascade {
				Frustum frustum;

				Projection projection;
				Transform3D transform;
				real_t zfar;
				real_t split;
				real_t shadow_texel_size;
				real_t bias_scale;
				real_t range_begin;
				Vector2 uv_scale;
				// Kept in two parts (near_cascades_cached, far_cascades_cached): its still casters culled apart from
				// those that move. Its window then starts at origin_x, origin_y units of `unit` metres in the light's
				// plane (units across the window), its near plane at depth_step steps of the depth grid.
				bool cached = false;
				bool in_turns = false; // Drawn in some frames and kept for the others.
				bool cached_far = false; // As the setting that keeps it has it: far_cascades_cached, not near_cascades_cached.
				double unit = 0.0;
				int64_t origin_x = 0;
				int64_t origin_y = 0;
				int64_t units = 0;
				int64_t depth_step = 0;
				// Its casters culled to those whose shadow can land on a receiver the camera sees (Bittner et al.
				// 2011, cull_hidden_casters), the receivers taken between these view depths, and grown by the soft
				// shadows' widest blocker search.
				bool masked = false;
				// The GPU-culled MultiMesh records drawn into it culled to the receivers in the depth pre-pass (and, under
				// volumetric fog, the froxels the screen reads): `masked` but also with fog, which leaves the CPU's off.
				bool gpu_masked = false;
				// Cached: its moving part may be culled to the receivers (the still part serves later views).
				bool moving_masked = false;
				real_t receiver_near = 0.0;
				real_t receiver_far = 0.0;
				real_t soft_expand = 0.0;
				real_t receiver_grow = 0.0;
				real_t receiver_move = 0.0;
				// Kept for some frames: its casters that go places culled apart, those that moved since this frame, and
				// flagged when one started after the cascade was last drawn.
				bool movers_apart = false;
				uint64_t movers_since = 0;
				uint64_t movers_drawn_frame = 0;

			} cascades[RendererSceneRender::MAX_DIRECTIONAL_LIGHT_CASCADES]; //max 4 cascades
			uint32_t cascade_count;
			// The cascades culled and drawn this frame, a bit each: the others keep last frame's (the far cascades take
			// turns, `far_cascades_every_other_frame`).
			uint32_t drawn_cascades;

		} shadows[RendererSceneRender::MAX_DIRECTIONAL_LIGHTS];

		uint32_t shadow_count;
		// The directional cascades' casters culled by a receiver mask this frame (cull_hidden_casters).
		bool receiver_mask = false;
		// The GPU masks (per MultiMesh record, from the depth): also under volumetric fog, whose froxels mark them.
		bool receiver_mask_gpu = false;
		// The GPU masks are the CPU's own grids (shadow_receiver_masks_from_culling()), for the cascades kept for later
		// frames too. Those take their receivers from the camera's frustum grown by this much (0: none is drawn), where the
		// camera may look until they are drawn again.
		bool receiver_mask_boxes = false;
		real_t kept_receiver_grow = 0.0;
		Frustum kept_receiver_frustum;
		// With volumetric fog, the CPU's mask also counts the camera's air up to the fog's length as receivers
		// (0: no fog).
		real_t receiver_fog_length = 0.0;

		struct SDFGI {
			//have arrays here because SDFGI functions expects this, plus regions can have areas
			AABB region_aabb[SDFGI_MAX_CASCADES * SDFGI_MAX_REGIONS_PER_CASCADE]; //max 3 regions per cascade
			uint32_t region_cascade[SDFGI_MAX_CASCADES * SDFGI_MAX_REGIONS_PER_CASCADE]; //max 3 regions per cascade
			uint32_t region_count = 0;

			uint32_t cascade_light_index[SDFGI_MAX_CASCADES];
			uint32_t cascade_light_count = 0;

		} sdfgi;

		SpinLock lock;

		Frustum frustum;

		// Raytracing: wider AABB cull volume for TLAS and light gathering.
		bool rt_enabled = false;
		// The ray-traced instance lists are gathered: path tracing, or a raster frame's ray-traced GI tier
		// (docs/ideas/raster-selective-rt-tier.md), which keeps raster shadows (rt_enabled false).
		bool rt_gather = false;
		// The raster draw reads the culled geometry list beyond screen overlays (pathtracing_uses_raster_list): when false,
		// the per-instance pairing is left for later (its dirty flags stay set) and the occlusion buffer goes unused.
		bool raster_list_used = true;
		uint32_t relief_signature = 0; // the displacement fade's settings: what a kept cascade's displaced casters were drawn with
		bool motion_bound_still = true; // cached_motion_bound: material-swayed casters under half a texel are still
		AABB rt_aabb;
		// Off-screen instances whose bounding sphere spans less than this ratio of radius to distance
		// stay out of the TLAS (rendering/pathtracing/cull_min_size); 0 keeps them.
		Vector3 rt_cam_origin;
		real_t rt_min_size_ratio = 0.0;
	} cull;

	static int _cached_cascade_free_layer(const InstanceLightData::ShadowView *p_view, int p_cascade);
	void _plan_cached_cascade(InstanceLightData::ShadowView *p_view, int p_cascade, const Cull::Shadow::Cascade &p_cascade_data, RID p_light_instance, RID p_light_base, const LocalVector<ShadowStillCaster> &p_still, RendererSceneRender::RenderShadowData &r_shadow_data);

	struct VisibilityCullData {
		uint64_t viewport_mask;
		Scenario *scenario = nullptr;
		Vector3 camera_position;
		uint32_t cull_offset;
		uint32_t cull_count;
	};

	void _visibility_cull_threaded(uint32_t p_thread, VisibilityCullData *cull_data);
	void _visibility_cull(const VisibilityCullData &cull_data, uint64_t p_from, uint64_t p_to);
	template <bool p_fade_check>
	_FORCE_INLINE_ int _visibility_range_check(InstanceVisibilityData &r_vis_data, const Vector3 &p_camera_pos, uint64_t p_viewport_mask);
	// This render's camera culls MultiMeshes per record on the GPU (raster, not path traced): widen by record_slack.
	bool visibility_record_ranges = false;
	float _visibility_record_slack(const Instance *p_instance) const;
	bool _visibility_rays_in_range(const InstanceVisibilityData &p_vis_data, const Vector3 &p_camera_pos) const;
	// A directional light's kept shadow layers draw a MultiMesh's records by their ranges from here: the camera where it
	// last was SHADOW_RECORD_EYE_STEP away from it, so a still layer stays right and a page redraws once a step, only
	// under the MultiMeshes with a range's edge among their records (_shadow_record_signature()) and the casters their
	// material shapes by the camera's distance (_shadow_camera_signature()).
	static constexpr float SHADOW_RECORD_EYE_STEP = 2.0f;
	Vector3 shadow_record_eye;
	uint32_t _shadow_record_signature(const InstanceVisibilityData &p_vis_data) const;
	uint32_t _lamp_record_signature(const InstanceLightData *p_light) const;
	bool _lamp_records_changed(const InstanceLightData *p_light, RID p_viewport) const;
	void _lamp_records_drawn(InstanceLightData *p_light, RID p_viewport) const;
	uint32_t _shadow_camera_signature(const Instance *p_instance, const AABB &p_aabb) const;

	struct CullData {
		Cull *cull = nullptr;
		Scenario *scenario = nullptr;
		RID shadow_atlas;
		Transform3D cam_transform;
		uint32_t visible_layers;
		Instance *render_reflection_probe = nullptr;
		const RendererSceneOcclusionCull::HZBuffer *occlusion_buffer;
		const Projection *camera_matrix;
		uint64_t visibility_viewport_mask;
	};

	void _scene_cull_threaded(uint32_t p_thread, CullData *cull_data);
	void _scene_cull(CullData &cull_data, InstanceCullResult &cull_result, uint64_t p_from, uint64_t p_to);
	LocalVector<float> shadow_receiver_grids; // A grid per directional light and cascade (RenderShadowData::receiver_grid).
	void _cull_hidden_shadow_casters(const Transform3D &p_cam_transform, const Projection &p_cam_projection);
	static _FORCE_INLINE_ AABB _instance_bounds_aabb(const InstanceBounds &p_bounds) {
		return AABB(Vector3(p_bounds.bounds[0], p_bounds.bounds[1], p_bounds.bounds[2]), Vector3(p_bounds.bounds[3] - p_bounds.bounds[0], p_bounds.bounds[4] - p_bounds.bounds[1], p_bounds.bounds[5] - p_bounds.bounds[2]));
	}
	static void _scene_particles_set_view_axis(RID p_particles, const Vector3 &p_axis, const Vector3 &p_up_axis);
	// Requests simulation and view sorting for a visible particle system. Returns false when it is inactive.
	bool _scene_particles_request_process(CullData &p_cull_data, RID p_particles);
	// The occlusion buffer only serves the raster draw; path-traced frames without it skip its update and test.
	bool _occlusion_culling_is_used(RID p_environment, RID p_viewport) const { return !scene_render->pathtracing_is_used(p_environment, p_viewport) || scene_render->pathtracing_uses_raster_list(); }
	_FORCE_INLINE_ bool _visibility_parent_check(const CullData &p_cull_data, const InstanceData &p_instance_data);

	static void _share_probe_faces(InstanceReflectionProbeData &r_probe, uint32_t p_faces_per_turn);
	bool _render_reflection_probe_step(Instance *p_instance, int p_step, uint32_t p_faces = 0x3F);
	uint64_t probe_pass = 0;

	// The shadow budget's order (_render_scene): positional lights by importance, most first.
	struct PositionalShadowOrder {
		float importance = 0.0f;
		float coverage = 0.0f;
		uint32_t index = 0;
		bool operator()(const PositionalShadowOrder &p_a, const PositionalShadowOrder &p_b) const { return p_a.importance > p_b.importance; }
	};
	static float _light_screen_coverage(Instance *ins, const RendererSceneRender::CameraData *p_camera_data);
	void _render_scene(const RendererSceneRender::CameraData *p_camera_data, const Ref<RenderSceneBuffers> &p_render_buffers, RID p_environment, RID p_force_camera_attributes, RID p_compositor, uint32_t p_visible_layers, RID p_scenario, RID p_viewport, RID p_shadow_atlas, RID p_reflection_probe, int p_reflection_probe_pass, float p_screen_mesh_lod_threshold, float p_window_output_max_value, bool p_using_shadows = true, RenderingServerTypes::RenderInfo *r_render_info = nullptr);
	void render_empty_scene(const Ref<RenderSceneBuffers> &p_render_buffers, RID p_scenario, RID p_shadow_atlas, float p_window_output_max_value);

	void render_camera(const Ref<RenderSceneBuffers> &p_render_buffers, RID p_camera, RID p_scenario, RID p_viewport, Size2 p_viewport_size, uint32_t p_jitter_phase_count, float p_screen_mesh_lod_threshold, RID p_shadow_atlas, Ref<XRInterface> &p_xr_interface, float p_window_output_max_value, RenderingServerTypes::RenderInfo *r_render_info = nullptr);
	void update_dirty_instances() const;

	void render_particle_colliders();
	virtual void render_probes();

	TypedArray<Image> bake_render_uv2(RID p_base, const TypedArray<RID> &p_material_overrides, const Size2i &p_image_size);
	PackedByteArray bake_render_area_light_atlas(const TypedArray<RID> &p_area_light_textures, const TypedArray<Rect2> &p_area_light_atlas_texture_rects, const Size2i &p_size, int p_mipmaps);

	//pass to scene render

	/* ENVIRONMENT API */

#ifdef PASSBASE
#undef PASSBASE
#endif

#define PASSBASE scene_render

	PASS1(voxel_gi_set_quality, RSE::VoxelGIQuality)

	/* SKY API */

	PASS0R(RID, sky_allocate)
	PASS1(sky_initialize, RID)

	PASS2(sky_set_radiance_size, RID, int)
	PASS2(sky_set_mode, RID, RSE::SkyMode)
	PASS2(sky_set_material, RID, RID)
	PASS3(sky_set_reprojection_layer, RID, const Vector3 &, float)
	PASS4R(Ref<Image>, sky_bake_panorama, RID, float, bool, const Size2i &)
	PASS5(sky_bake_panorama_async, RID, float, bool, const Size2i &, const Callable &)
	PASS3(shader_prepare_replacement, RID, RID, const Callable &)
	PASS4(shader_prepare_for_mesh, RID, RID, bool, const Callable &)

	// Compositor effect

	PASS0R(RID, compositor_effect_allocate)
	PASS1(compositor_effect_initialize, RID)

	PASS1RC(bool, is_compositor_effect, RID)

	PASS2(compositor_effect_set_enabled, RID, bool)
	PASS3(compositor_effect_set_callback, RID, RSE::CompositorEffectCallbackType, const Callable &)
	PASS3(compositor_effect_set_flag, RID, RSE::CompositorEffectFlags, bool)

	// Compositor

	PASS0R(RID, compositor_allocate)
	PASS1(compositor_initialize, RID)

	PASS1RC(bool, is_compositor, RID)

	PASS2(compositor_set_compositor_effects, RID, const TypedArray<RID> &)

	// Environment

	PASS0R(RID, environment_allocate)
	PASS1(environment_initialize, RID)

	PASS1RC(bool, is_environment, RID)

	// Background
	PASS2(environment_set_background, RID, RSE::EnvironmentBG)
	PASS2(environment_set_sky, RID, RID)
	PASS2(environment_set_sky_custom_fov, RID, float)
	PASS2(environment_set_sky_orientation, RID, const Basis &)
	PASS2(environment_set_bg_color, RID, const Color &)
	PASS3(environment_set_bg_energy, RID, float, float)
	PASS2(environment_set_canvas_max_layer, RID, int)
	PASS6(environment_set_ambient_light, RID, const Color &, RSE::EnvironmentAmbientSource, float, float, RSE::EnvironmentReflectionSource)
	PASS2(environment_set_camera_feed_id, RID, int)

	PASS1RC(RSE::EnvironmentBG, environment_get_background, RID)
	PASS1RC(RID, environment_get_sky, RID)
	PASS1RC(float, environment_get_sky_custom_fov, RID)
	PASS1RC(Basis, environment_get_sky_orientation, RID)
	PASS1RC(Color, environment_get_bg_color, RID)
	PASS1RC(float, environment_get_bg_energy_multiplier, RID)
	PASS1RC(float, environment_get_bg_intensity, RID)
	PASS1RC(int, environment_get_canvas_max_layer, RID)
	PASS1RC(RSE::EnvironmentAmbientSource, environment_get_ambient_source, RID)
	PASS1RC(Color, environment_get_ambient_light, RID)
	PASS1RC(float, environment_get_ambient_light_energy, RID)
	PASS1RC(float, environment_get_ambient_sky_contribution, RID)
	PASS1RC(RSE::EnvironmentReflectionSource, environment_get_reflection_source, RID)

	// Tonemap
	PASS4(environment_set_tonemap, RID, RSE::EnvironmentToneMapper, float, float)
	PASS2(environment_set_tonemap_agx_contrast, RID, float)
	PASS1RC(RSE::EnvironmentToneMapper, environment_get_tone_mapper, RID)
	PASS1RC(float, environment_get_exposure, RID)
	PASS3RC(float, environment_get_white, RID, bool, float)

	// Fog
	PASS11(environment_set_fog, RID, bool, const Color &, float, float, float, float, float, float, float, RSE::EnvironmentFogMode)

	PASS1RC(bool, environment_get_fog_enabled, RID)
	PASS1RC(Color, environment_get_fog_light_color, RID)
	PASS1RC(float, environment_get_fog_light_energy, RID)
	PASS1RC(float, environment_get_fog_sun_scatter, RID)
	PASS1RC(float, environment_get_fog_density, RID)
	PASS1RC(float, environment_get_fog_sky_affect, RID)
	PASS1RC(float, environment_get_fog_height, RID)
	PASS1RC(float, environment_get_fog_height_density, RID)
	PASS3(environment_set_fog_height_falloff, RID, float, float)
	PASS1RC(float, environment_get_fog_height_falloff, RID)
	PASS1RC(float, environment_get_fog_height_start, RID)
	PASS1RC(float, environment_get_fog_aerial_perspective, RID)
	PASS1RC(RSE::EnvironmentFogMode, environment_get_fog_mode, RID)

	PASS2(environment_set_volumetric_fog_ground_ambient, RID, bool)
	PASS2(environment_set_volumetric_fog_volume_size, int, int)
	PASS1(environment_set_volumetric_fog_filter_active, bool)
	PASS1(environment_set_volumetric_fog_sampling, RSE::EnvironmentVolumetricFogSampling)

	// Depth Fog
	PASS4(environment_set_fog_depth, RID, float, float, float)
	PASS1RC(float, environment_get_fog_depth_curve, RID)
	PASS1RC(float, environment_get_fog_depth_begin, RID)
	PASS1RC(float, environment_get_fog_depth_end, RID)

	// Volumentric Fog
	PASS14(environment_set_volumetric_fog, RID, bool, float, const Color &, const Color &, float, float, float, float, float, bool, float, float, float)

	PASS1RC(bool, environment_get_volumetric_fog_enabled, RID)
	PASS1RC(float, environment_get_volumetric_fog_density, RID)
	PASS1RC(Color, environment_get_volumetric_fog_scattering, RID)
	PASS1RC(Color, environment_get_volumetric_fog_emission, RID)
	PASS1RC(float, environment_get_volumetric_fog_emission_energy, RID)
	PASS1RC(float, environment_get_volumetric_fog_anisotropy, RID)
	PASS1RC(float, environment_get_volumetric_fog_length, RID)
	PASS1RC(float, environment_get_volumetric_fog_detail_spread, RID)
	PASS1RC(float, environment_get_volumetric_fog_gi_inject, RID)
	PASS1RC(float, environment_get_volumetric_fog_sky_affect, RID)
	PASS1RC(bool, environment_get_volumetric_fog_temporal_reprojection, RID)
	PASS1RC(float, environment_get_volumetric_fog_temporal_reprojection_amount, RID)
	PASS1RC(float, environment_get_volumetric_fog_ambient_inject, RID)
	PASS1RC(bool, environment_get_volumetric_fog_ground_ambient, RID)

	// Glow
	PASS13(environment_set_glow, RID, bool, Vector<float>, float, float, float, float, RSE::EnvironmentGlowBlendMode, float, float, float, float, RID)

	PASS1RC(bool, environment_get_glow_enabled, RID)
	PASS1RC(Vector<float>, environment_get_glow_levels, RID)
	PASS1RC(float, environment_get_glow_intensity, RID)
	PASS1RC(float, environment_get_glow_strength, RID)
	PASS1RC(float, environment_get_glow_bloom, RID)
	PASS1RC(float, environment_get_glow_mix, RID)
	PASS1RC(RSE::EnvironmentGlowBlendMode, environment_get_glow_blend_mode, RID)
	PASS1RC(float, environment_get_glow_hdr_bleed_threshold, RID)
	PASS1RC(float, environment_get_glow_hdr_luminance_cap, RID)
	PASS1RC(float, environment_get_glow_hdr_bleed_scale, RID)
	PASS1RC(float, environment_get_glow_map_strength, RID)
	PASS1RC(RID, environment_get_glow_map, RID)

	PASS1(environment_glow_set_use_bicubic_upscale, bool)

	// SSR
	PASS6(environment_set_ssr, RID, bool, int, float, float, float)

	PASS1RC(bool, environment_get_ssr_enabled, RID)
	PASS1RC(int, environment_get_ssr_max_steps, RID)
	PASS1RC(float, environment_get_ssr_fade_in, RID)
	PASS1RC(float, environment_get_ssr_fade_out, RID)
	PASS1RC(float, environment_get_ssr_depth_tolerance, RID)

	PASS1(environment_set_ssr_half_size, bool)
	PASS1(environment_set_ssr_roughness_quality, RSE::EnvironmentSSRRoughnessQuality)

	// SSAO
	PASS10(environment_set_ssao, RID, bool, float, float, float, float, float, float, float, float)

	PASS1RC(bool, environment_get_ssao_enabled, RID)
	PASS1RC(float, environment_get_ssao_radius, RID)
	PASS1RC(float, environment_get_ssao_intensity, RID)
	PASS1RC(float, environment_get_ssao_power, RID)
	PASS1RC(float, environment_get_ssao_detail, RID)
	PASS1RC(float, environment_get_ssao_horizon, RID)
	PASS1RC(float, environment_get_ssao_sharpness, RID)
	PASS1RC(float, environment_get_ssao_direct_light_affect, RID)
	PASS1RC(float, environment_get_ssao_ao_channel_affect, RID)

	PASS6(environment_set_ssao_quality, RSE::EnvironmentSSAOQuality, bool, float, int, float, float)

	// SSIL
	PASS6(environment_set_ssil, RID, bool, float, float, float, float)

	PASS1RC(bool, environment_get_ssil_enabled, RID)
	PASS1RC(float, environment_get_ssil_radius, RID)
	PASS1RC(float, environment_get_ssil_intensity, RID)
	PASS1RC(float, environment_get_ssil_sharpness, RID)
	PASS1RC(float, environment_get_ssil_normal_rejection, RID)

	PASS6(environment_set_ssil_quality, RSE::EnvironmentSSILQuality, bool, float, int, float, float)

	// SDFGI

	PASS11(environment_set_sdfgi, RID, bool, int, float, RSE::EnvironmentSDFGIYScale, bool, float, bool, float, float, float)

	PASS1RC(bool, environment_get_sdfgi_enabled, RID)
	PASS1RC(int, environment_get_sdfgi_cascades, RID)
	PASS1RC(float, environment_get_sdfgi_min_cell_size, RID)
	PASS1RC(bool, environment_get_sdfgi_use_occlusion, RID)
	PASS1RC(float, environment_get_sdfgi_bounce_feedback, RID)
	PASS1RC(bool, environment_get_sdfgi_read_sky_light, RID)
	PASS1RC(float, environment_get_sdfgi_energy, RID)
	PASS1RC(float, environment_get_sdfgi_normal_bias, RID)
	PASS1RC(float, environment_get_sdfgi_probe_bias, RID)
	PASS1RC(RSE::EnvironmentSDFGIYScale, environment_get_sdfgi_y_scale, RID)

	PASS1(environment_set_sdfgi_ray_count, RSE::EnvironmentSDFGIRayCount)
	PASS1(environment_set_sdfgi_frames_to_converge, RSE::EnvironmentSDFGIFramesToConverge)
	PASS1(environment_set_sdfgi_frames_to_update_light, RSE::EnvironmentSDFGIFramesToUpdateLight)

	// Pathtracing
	PASS7(environment_set_pathtracing, RID, bool, int, int, int, RSE::PathtracingDenoiser, bool)

	PASS1RC(bool, environment_get_pathtracing_enabled, RID)
	PASS1RC(bool, environment_get_pathtracing_sky_shader_enabled, RID)
	PASS1RC(int, environment_get_pathtracing_debug_mode, RID)
	PASS1RC(int, environment_get_pathtracing_samples_per_pixel, RID)
	PASS1RC(int, environment_get_pathtracing_max_bounces, RID)
	PASS1RC(RSE::PathtracingDenoiser, environment_get_pathtracing_denoiser, RID)

	// Adjustment
	PASS7(environment_set_adjustment, RID, bool, float, float, float, bool, RID)

	PASS1RC(bool, environment_get_adjustments_enabled, RID)
	PASS1RC(float, environment_get_adjustments_brightness, RID)
	PASS1RC(float, environment_get_adjustments_contrast, RID)
	PASS1RC(float, environment_get_adjustments_saturation, RID)
	PASS1RC(bool, environment_get_use_1d_color_correction, RID)
	PASS1RC(RID, environment_get_color_correction, RID)

	PASS3R(Ref<Image>, environment_bake_panorama, RID, bool, const Size2i &)

	PASS3(screen_space_roughness_limiter_set_active, bool, float, float)
	PASS1(sub_surface_scattering_set_quality, RSE::SubSurfaceScatteringQuality)
	PASS2(sub_surface_scattering_set_scale, float, float)

	PASS1(positional_soft_shadow_filter_set_quality, RSE::ShadowQuality)
	PASS1(directional_soft_shadow_filter_set_quality, RSE::ShadowQuality)

	PASS2(sdfgi_set_debug_probe_select, const Vector3 &, const Vector3 &)

	/* Render Buffers */

	PASS0R(Ref<RenderSceneBuffers>, render_buffers_create)
	PASS1(gi_set_use_half_resolution, bool)

	/* Misc */
	PASS1(set_debug_draw_mode, RSE::ViewportDebugDraw)

	PASS0(motion_vectors_requested)
	PASS1(decals_set_filter, RSE::DecalFilter)
	PASS1(light_projectors_set_filter, RSE::LightProjectorFilter)
	PASS1(lightmaps_set_bicubic_filter, bool)
	PASS1(material_set_use_debanding, bool)

	virtual void update();

	bool free(RID p_rid);

	void set_scene_render(RendererSceneRender *p_scene_render);

	virtual void update_visibility_notifiers();
	virtual bool viewport_wants_gpu_time(RID p_viewport) const override;
	virtual void viewport_set_gpu_time(RID p_viewport, uint64_t p_frame, float p_msec) override;

	/* INTERPOLATION */

	void update_interpolation_tick(bool p_process = true);
	void update_interpolation_frame(bool p_process = true);
	virtual void set_physics_interpolation_enabled(bool p_enabled);

	struct InterpolationData {
		bool interpolation_enabled = false;
	} _interpolation_data;

	RendererSceneCull();
	virtual ~RendererSceneCull();
};
