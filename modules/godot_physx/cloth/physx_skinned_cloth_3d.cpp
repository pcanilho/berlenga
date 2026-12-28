/**************************************************************************/
/*  physx_skinned_cloth_3d.cpp                                            */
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

#include "physx_skinned_cloth_3d.h"

#include "core/config/engine.h"
#include "core/math/face3.h"
#include "core/math/geometry_3d.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/templates/hash_map.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/3d/physics/collision_shape_3d.h"
#include "scene/3d/physics/physical_bone_3d.h"
#include "scene/3d/physics/physical_bone_simulator_3d.h"
#include "scene/3d/skeleton_3d.h"
#include "scene/resources/3d/box_shape_3d.h"
#include "scene/resources/3d/capsule_shape_3d.h"
#include "scene/resources/3d/skin.h"
#include "scene/resources/3d/sphere_shape_3d.h"
#include "scene/resources/3d/world_3d.h"
#include "scene/resources/material.h"
#include "scene/resources/mesh.h"
#include "scene/resources/texture_rd.h"
#include "scene/scene_string_names.h"
#include "servers/physics_3d/physics_server_3d.h"

#include "modules/modules_enabled.gen.h" // For weather.
#include "modules/world/world_contracts.h"

namespace {

const char *CLOTH_RENDER_SHADER = R"(
shader_type spatial;
render_mode cull_disabled, rt_vertex_dynamic;

// Drawn from PhysXSkinnedCloth3D's simulated positions: CUSTOM0.x is the
// particle each vertex belongs to, looked up in the solver's output images.
// rt_vertex_dynamic: the path tracer recaptures it every frame, as the solver
// rewrites those images in place without any uniform changing.
uniform sampler2D cloth_positions : filter_nearest, repeat_disable;
uniform sampler2D cloth_normals : filter_nearest, repeat_disable;
uniform int texture_width = 1;
uniform float normal_sign = 1.0;
uniform sampler2D albedo_texture : source_color, filter_linear_mipmap, repeat_enable, hint_default_white;
uniform vec4 albedo_color : source_color = vec4(1.0);
uniform float roughness : hint_range(0.0, 1.0) = 0.9;
uniform float cloth_wetness = 0.0; // PhysXSkinnedCloth3D's wetness, 0 dry .. 1 soaked
uniform float cloth_wade_line = -1000000.0; // world y: fabric below it has been under water (wading)
uniform float cloth_wade_wet = 0.0; // that band's wetness

void vertex() {
	int i = int(CUSTOM0.x + 0.5);
	ivec2 px = ivec2(i % texture_width, i / texture_width);
	// The rest pose's tangent frame, turned with the simulated normal (for a normal map; a mesh without tangents has
	// none to turn).
	float handedness = dot(cross(NORMAL, TANGENT), BINORMAL) < 0.0 ? -1.0 : 1.0;
	VERTEX = texelFetch(cloth_positions, px, 0).xyz;
	NORMAL = normalize(texelFetch(cloth_normals, px, 0).xyz * normal_sign);
	vec3 tangent = TANGENT - NORMAL * dot(NORMAL, TANGENT);
	if (dot(tangent, tangent) > 1e-8) {
		TANGENT = normalize(tangent);
		BINORMAL = cross(NORMAL, TANGENT) * handedness;
	}
}

void fragment() {
	vec4 c = texture(albedo_texture, UV) * albedo_color;
	// Wet fabric: water in the weave lowers the index contrast at each fibre, so light scatters deeper and more of it is
	// absorbed (Lekner and Dorf 1988, n = 1.33); a soaked surface turns a little glossier only near saturation.
	vec3 wet_albedo = c.rgb * 0.4 / (1.0 - 0.6 * c.rgb);
	// Waded: soaked up to the band's top, a ragged 2 cm tide line where the wicking stops.
	float wet_y = (INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).y;
	// The wicking front climbs unevenly along the weave: a wavering edge, a couple of centimetres.
	float wet_line = cloth_wade_line + 0.012 * sin(UV.x * 41.0 + 2.0 * sin(UV.x * 13.0)) + 0.007 * sin(UV.x * 117.0 + UV.y * 9.0);
	float wet_here = max(cloth_wetness, cloth_wade_wet * (1.0 - smoothstep(wet_line - 0.012, wet_line, wet_y)));
	ALBEDO = mix(c.rgb, wet_albedo, clamp(2.0 * wet_here, 0.0, 1.0));
	ROUGHNESS = roughness * (1.0 - 0.12 * smoothstep(0.8, 1.0, wet_here));
	// Single-layer cloth shows both sides (capes, open hems): light the back
	// faces from their own side.
	if (!FRONT_FACING) {
		NORMAL = -NORMAL;
	}
}
)";

// Body capsules between consecutive bones, by humanoid-profile name or the
// common Unreal-style name (radii at each end in meters).
struct CapsuleSpec {
	const char *a[2];
	const char *b[2];
	float ra;
	float rb;
};
const CapsuleSpec CAPSULE_SPECS[] = {
	{ { "Hips", "pelvis" }, { "Spine", "spine_01" }, 0.15f, 0.14f },
	{ { "Spine", "spine_01" }, { "Chest", "spine_02" }, 0.14f, 0.15f },
	{ { "Chest", "spine_02" }, { "UpperChest", "spine_03" }, 0.15f, 0.15f },
	{ { "UpperChest", "spine_03" }, { "Neck", "neck_01" }, 0.14f, 0.08f },
	{ { "LeftUpperLeg", "thigh_l" }, { "LeftLowerLeg", "calf_l" }, 0.085f, 0.06f },
	{ { "LeftLowerLeg", "calf_l" }, { "LeftFoot", "foot_l" }, 0.058f, 0.045f },
	{ { "RightUpperLeg", "thigh_r" }, { "RightLowerLeg", "calf_r" }, 0.085f, 0.06f },
	{ { "RightLowerLeg", "calf_r" }, { "RightFoot", "foot_r" }, 0.058f, 0.045f },
	{ { "LeftUpperArm", "upperarm_l" }, { "LeftLowerArm", "lowerarm_l" }, 0.048f, 0.04f },
	{ { "LeftLowerArm", "lowerarm_l" }, { "LeftHand", "hand_l" }, 0.04f, 0.032f },
	{ { "RightUpperArm", "upperarm_r" }, { "RightLowerArm", "lowerarm_r" }, 0.048f, 0.04f },
	{ { "RightLowerArm", "lowerarm_r" }, { "RightHand", "hand_r" }, 0.04f, 0.032f },
};

int find_bone_any(Skeleton3D *p_skeleton, const char *const p_names[2]) {
	for (int i = 0; i < 2; i++) {
		int b = p_skeleton->find_bone(p_names[i]);
		if (b >= 0) {
			return b;
		}
	}
	return -1;
}

float bits_as_float(uint32_t p_u) {
	float f;
	memcpy(&f, &p_u, 4);
	return f;
}

void put_mat4(float *r_dst, const Transform3D &p_t) {
	for (int c = 0; c < 3; c++) {
		const Vector3 col = p_t.basis.get_column(c);
		r_dst[c * 4 + 0] = col.x;
		r_dst[c * 4 + 1] = col.y;
		r_dst[c * 4 + 2] = col.z;
		r_dst[c * 4 + 3] = 0.0f;
	}
	r_dst[12] = p_t.origin.x;
	r_dst[13] = p_t.origin.y;
	r_dst[14] = p_t.origin.z;
	r_dst[15] = 1.0f;
}

} // namespace

void PhysXSkinnedCloth3D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_mesh_instance_path", "path"), &PhysXSkinnedCloth3D::set_mesh_instance_path);
	ClassDB::bind_method(D_METHOD("get_mesh_instance_path"), &PhysXSkinnedCloth3D::get_mesh_instance_path);
	ClassDB::bind_method(D_METHOD("set_body_mesh_path", "path"), &PhysXSkinnedCloth3D::set_body_mesh_path);
	ClassDB::bind_method(D_METHOD("get_body_mesh_path"), &PhysXSkinnedCloth3D::get_body_mesh_path);
	ClassDB::bind_method(D_METHOD("set_surface", "surface"), &PhysXSkinnedCloth3D::set_surface);
	ClassDB::bind_method(D_METHOD("get_surface"), &PhysXSkinnedCloth3D::get_surface);
	ClassDB::bind_method(D_METHOD("set_render_material", "material"), &PhysXSkinnedCloth3D::set_render_material);
	ClassDB::bind_method(D_METHOD("get_render_material"), &PhysXSkinnedCloth3D::get_render_material);
	ClassDB::bind_method(D_METHOD("set_max_distances", "distances"), &PhysXSkinnedCloth3D::set_max_distances);
	ClassDB::bind_method(D_METHOD("get_max_distances"), &PhysXSkinnedCloth3D::get_max_distances);
	ClassDB::bind_method(D_METHOD("set_pin_height", "height"), &PhysXSkinnedCloth3D::set_pin_height);
	ClassDB::bind_method(D_METHOD("get_pin_height"), &PhysXSkinnedCloth3D::get_pin_height);
	ClassDB::bind_method(D_METHOD("set_max_distance", "distance"), &PhysXSkinnedCloth3D::set_max_distance);
	ClassDB::bind_method(D_METHOD("get_max_distance"), &PhysXSkinnedCloth3D::get_max_distance);
	ClassDB::bind_method(D_METHOD("set_use_vertex_color", "enabled"), &PhysXSkinnedCloth3D::set_use_vertex_color);
	ClassDB::bind_method(D_METHOD("get_use_vertex_color"), &PhysXSkinnedCloth3D::get_use_vertex_color);
	ClassDB::bind_method(D_METHOD("get_effective_max_distances"), &PhysXSkinnedCloth3D::get_effective_max_distances);
	ClassDB::bind_method(D_METHOD("compute_height_ramp"), &PhysXSkinnedCloth3D::compute_height_ramp);
	ClassDB::bind_method(D_METHOD("set_substeps", "substeps"), &PhysXSkinnedCloth3D::set_substeps);
	ClassDB::bind_method(D_METHOD("get_substeps"), &PhysXSkinnedCloth3D::get_substeps);
	ClassDB::bind_method(D_METHOD("set_stiffness", "stiffness"), &PhysXSkinnedCloth3D::set_stiffness);
	ClassDB::bind_method(D_METHOD("get_stiffness"), &PhysXSkinnedCloth3D::get_stiffness);
	ClassDB::bind_method(D_METHOD("set_bend_stiffness", "stiffness"), &PhysXSkinnedCloth3D::set_bend_stiffness);
	ClassDB::bind_method(D_METHOD("get_bend_stiffness"), &PhysXSkinnedCloth3D::get_bend_stiffness);
	ClassDB::bind_method(D_METHOD("set_damping", "damping"), &PhysXSkinnedCloth3D::set_damping);
	ClassDB::bind_method(D_METHOD("get_damping"), &PhysXSkinnedCloth3D::get_damping);
	ClassDB::bind_method(D_METHOD("set_thickness", "thickness"), &PhysXSkinnedCloth3D::set_thickness);
	ClassDB::bind_method(D_METHOD("get_thickness"), &PhysXSkinnedCloth3D::get_thickness);
	ClassDB::bind_method(D_METHOD("set_backstop", "distance"), &PhysXSkinnedCloth3D::set_backstop);
	ClassDB::bind_method(D_METHOD("get_backstop"), &PhysXSkinnedCloth3D::get_backstop);
	ClassDB::bind_method(D_METHOD("set_self_collision", "enabled"), &PhysXSkinnedCloth3D::set_self_collision);
	ClassDB::bind_method(D_METHOD("get_self_collision"), &PhysXSkinnedCloth3D::get_self_collision);
	ClassDB::bind_method(D_METHOD("set_self_collision_thickness", "thickness"), &PhysXSkinnedCloth3D::set_self_collision_thickness);
	ClassDB::bind_method(D_METHOD("get_self_collision_thickness"), &PhysXSkinnedCloth3D::get_self_collision_thickness);
	ClassDB::bind_method(D_METHOD("set_animation_drive", "drive"), &PhysXSkinnedCloth3D::set_animation_drive);
	ClassDB::bind_method(D_METHOD("set_use_world_gravity", "enabled"), &PhysXSkinnedCloth3D::set_use_world_gravity);
	ClassDB::bind_method(D_METHOD("get_use_world_gravity"), &PhysXSkinnedCloth3D::get_use_world_gravity);
	ClassDB::bind_method(D_METHOD("set_fixed_gravity", "gravity"), &PhysXSkinnedCloth3D::set_fixed_gravity);
	ClassDB::bind_method(D_METHOD("get_fixed_gravity"), &PhysXSkinnedCloth3D::get_fixed_gravity);
	ClassDB::bind_method(D_METHOD("set_extra_acceleration", "acceleration"), &PhysXSkinnedCloth3D::set_extra_acceleration);
	ClassDB::bind_method(D_METHOD("get_extra_acceleration"), &PhysXSkinnedCloth3D::get_extra_acceleration);
	ClassDB::bind_method(D_METHOD("set_wetness", "wetness"), &PhysXSkinnedCloth3D::set_wetness);
	ClassDB::bind_method(D_METHOD("get_wetness"), &PhysXSkinnedCloth3D::get_wetness);
	ClassDB::bind_method(D_METHOD("set_weather_wetting", "enable"), &PhysXSkinnedCloth3D::set_weather_wetting);
	ClassDB::bind_method(D_METHOD("is_weather_wetting"), &PhysXSkinnedCloth3D::is_weather_wetting);
	ClassDB::bind_method(D_METHOD("set_fabric_density", "density"), &PhysXSkinnedCloth3D::set_fabric_density);
	ClassDB::bind_method(D_METHOD("get_fabric_density"), &PhysXSkinnedCloth3D::get_fabric_density);
	ClassDB::bind_method(D_METHOD("set_water_capacity", "capacity"), &PhysXSkinnedCloth3D::set_water_capacity);
	ClassDB::bind_method(D_METHOD("get_water_capacity"), &PhysXSkinnedCloth3D::get_water_capacity);
	ClassDB::bind_method(D_METHOD("get_effective_gravity"), &PhysXSkinnedCloth3D::get_effective_gravity);
	ClassDB::bind_method(D_METHOD("get_animation_drive"), &PhysXSkinnedCloth3D::get_animation_drive);
	ClassDB::bind_method(D_METHOD("set_collide_with_body", "enabled"), &PhysXSkinnedCloth3D::set_collide_with_body);
	ClassDB::bind_method(D_METHOD("get_collide_with_body"), &PhysXSkinnedCloth3D::get_collide_with_body);
	ClassDB::bind_method(D_METHOD("set_use_physical_bones", "enabled"), &PhysXSkinnedCloth3D::set_use_physical_bones);
	ClassDB::bind_method(D_METHOD("get_use_physical_bones"), &PhysXSkinnedCloth3D::get_use_physical_bones);
	ClassDB::bind_method(D_METHOD("set_physical_bone_skip", "bones"), &PhysXSkinnedCloth3D::set_physical_bone_skip);
	ClassDB::bind_method(D_METHOD("get_physical_bone_skip"), &PhysXSkinnedCloth3D::get_physical_bone_skip);
	ClassDB::bind_method(D_METHOD("set_body_capsules", "capsules"), &PhysXSkinnedCloth3D::set_body_capsules);
	ClassDB::bind_method(D_METHOD("set_collision_radius_scale", "scale"), &PhysXSkinnedCloth3D::set_collision_radius_scale);
	ClassDB::bind_method(D_METHOD("get_collision_radius_scale"), &PhysXSkinnedCloth3D::get_collision_radius_scale);
	ClassDB::bind_method(D_METHOD("set_simulating", "simulating"), &PhysXSkinnedCloth3D::set_simulating);
	ClassDB::bind_method(D_METHOD("is_simulating"), &PhysXSkinnedCloth3D::is_simulating);
	ClassDB::bind_method(D_METHOD("set_followers", "followers"), &PhysXSkinnedCloth3D::set_followers);
	ClassDB::bind_method(D_METHOD("get_followers"), &PhysXSkinnedCloth3D::get_followers);
	ClassDB::bind_method(D_METHOD("set_auto_followers", "enabled"), &PhysXSkinnedCloth3D::set_auto_followers);
	ClassDB::bind_method(D_METHOD("get_auto_followers"), &PhysXSkinnedCloth3D::get_auto_followers);
	ClassDB::bind_method(D_METHOD("get_follower_instances"), &PhysXSkinnedCloth3D::get_follower_instances);
	ClassDB::bind_method(D_METHOD("rebuild"), &PhysXSkinnedCloth3D::rebuild);
	ClassDB::bind_method(D_METHOD("reset"), &PhysXSkinnedCloth3D::reset);
	ClassDB::bind_method(D_METHOD("get_particle_count"), &PhysXSkinnedCloth3D::get_particle_count);
	ClassDB::bind_method(D_METHOD("get_render_instance"), &PhysXSkinnedCloth3D::get_render_instance);
	ClassDB::bind_method(D_METHOD("get_vertex_particles"), &PhysXSkinnedCloth3D::get_vertex_particles);
	ClassDB::bind_method(D_METHOD("get_body_capsules"), &PhysXSkinnedCloth3D::get_body_capsules);

	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "mesh_instance_path", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "MeshInstance3D"), "set_mesh_instance_path", "get_mesh_instance_path");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "surface", PROPERTY_HINT_RANGE, "0,16,1"), "set_surface", "get_surface");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "render_material", PROPERTY_HINT_RESOURCE_TYPE, "ShaderMaterial"), "set_render_material", "get_render_material");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "followers", PROPERTY_HINT_ARRAY_TYPE, "NodePath"), "set_followers", "get_followers");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "auto_followers"), "set_auto_followers", "get_auto_followers");
	ADD_GROUP("Painting", "");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_FLOAT32_ARRAY, "max_distances"), "set_max_distances", "get_max_distances");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "pin_height", PROPERTY_HINT_RANGE, "-5,5,0.01,or_greater,or_less,suffix:m"), "set_pin_height", "get_pin_height");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "max_distance", PROPERTY_HINT_RANGE, "0,2,0.01,or_greater,suffix:m"), "set_max_distance", "get_max_distance");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "use_vertex_color"), "set_use_vertex_color", "get_use_vertex_color");
	ADD_GROUP("Simulation", "");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "substeps", PROPERTY_HINT_RANGE, "1,32,1"), "set_substeps", "get_substeps");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "stiffness", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_stiffness", "get_stiffness");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "bend_stiffness", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_bend_stiffness", "get_bend_stiffness");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "damping", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_damping", "get_damping");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "thickness", PROPERTY_HINT_RANGE, "0,0.1,0.001,suffix:m"), "set_thickness", "get_thickness");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "simulating"), "set_simulating", "is_simulating");
	ADD_GROUP("Collision", "");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "collide_with_body"), "set_collide_with_body", "get_collide_with_body");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "use_physical_bones"), "set_use_physical_bones", "get_use_physical_bones");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "physical_bone_skip"), "set_physical_bone_skip", "get_physical_bone_skip");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "body_mesh_path", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "MeshInstance3D"), "set_body_mesh_path", "get_body_mesh_path");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "collision_radius_scale", PROPERTY_HINT_RANGE, "0.1,3,0.01"), "set_collision_radius_scale", "get_collision_radius_scale");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "backstop", PROPERTY_HINT_RANGE, "-0.01,0.2,0.001,suffix:m"), "set_backstop", "get_backstop");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "animation_drive", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_animation_drive", "get_animation_drive");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "use_world_gravity"), "set_use_world_gravity", "get_use_world_gravity");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "fixed_gravity", PROPERTY_HINT_NONE, "suffix:m/s\u00b2"), "set_fixed_gravity", "get_fixed_gravity");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "extra_acceleration", PROPERTY_HINT_NONE, "suffix:m/s\u00b2"), "set_extra_acceleration", "get_extra_acceleration");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "self_collision"), "set_self_collision", "get_self_collision");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "self_collision_thickness", PROPERTY_HINT_RANGE, "0.001,0.1,0.001,suffix:m"), "set_self_collision_thickness", "get_self_collision_thickness");
	ADD_GROUP("Wetness", "");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "wetness", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_wetness", "get_wetness");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "weather_wetting"), "set_weather_wetting", "is_weather_wetting");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "fabric_density", PROPERTY_HINT_RANGE, "0.02,2,0.01,or_greater,suffix:kg/m\u00b2"), "set_fabric_density", "get_fabric_density");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "water_capacity", PROPERTY_HINT_RANGE, "0,4,0.01,or_greater"), "set_water_capacity", "get_water_capacity");
}

void PhysXSkinnedCloth3D::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			// Built on the next process tick, once siblings (the skeleton, the
			// source mesh) are in the tree too. Re-adding the node rebuilds it.
			if (!Engine::get_singleton()->is_editor_hint()) {
				set_process_internal(true);
				build_pending = true;
			}
		} break;
		case NOTIFICATION_INTERNAL_PROCESS: {
			if (build_pending) {
				_try_build();
			}
			if (built && simulating) {
				pending_delta += get_process_delta_time();
				// Normally the step runs in skeleton_updated (the final pose, after IK / spring bones). A frame in
				// which the skeleton doesn't update (a still pose) steps late, once that's known; with no capture
				// yet, the pose as it reads now (no modifiers) starts it off.
				if (!has_capture) {
					Skeleton3D *skeleton = ObjectDB::get_instance<Skeleton3D>(skeleton_id);
					if (skeleton != nullptr) {
						_capture_pose(skeleton);
					}
					_step();
				} else {
					callable_mp(this, &PhysXSkinnedCloth3D::_late_step).call_deferred();
				}
			}
		} break;
		case NOTIFICATION_EXIT_TREE: {
			_clear();
		} break;
	}
}

Ref<ShaderMaterial> PhysXSkinnedCloth3D::hide_material;
Ref<Shader> PhysXSkinnedCloth3D::render_shader;
Ref<Shader> PhysXSkinnedCloth3D::follower_shader;

// A follower's vertex: its triangle's particles (CUSTOM0.xyz), the offset along the interpolated normal (CUSTOM0.w), the
// second and third barycentrics (CUSTOM1.xy), its normal (CUSTOM1.zw, CUSTOM2.x) and tangent (CUSTOM2.yzw) in the
// triangle's frame (normal, the first edge made orthogonal to it, their cross product). The rest as the render copy.
static const char *FOLLOWER_VERTEX = R"(
vec3 cloth_p(int i) {
	return texelFetch(cloth_positions, ivec2(i % texture_width, i / texture_width), 0).xyz;
}
vec3 cloth_n(int i) {
	return texelFetch(cloth_normals, ivec2(i % texture_width, i / texture_width), 0).xyz * normal_sign;
}
void vertex() {
	float handedness = dot(cross(NORMAL, TANGENT), BINORMAL) < 0.0 ? -1.0 : 1.0;
	int i0 = int(CUSTOM0.x + 0.5);
	int i1 = int(CUSTOM0.y + 0.5);
	int i2 = int(CUSTOM0.z + 0.5);
	float b1 = CUSTOM1.x;
	float b2 = CUSTOM1.y;
	float b0 = 1.0 - b1 - b2;
	vec3 p0 = cloth_p(i0);
	vec3 p1 = cloth_p(i1);
	vec3 p2 = cloth_p(i2);
	vec3 n = b0 * cloth_n(i0) + b1 * cloth_n(i1) + b2 * cloth_n(i2);
	n = dot(n, n) > 1e-12 ? normalize(n) : vec3(0.0, 1.0, 0.0);
	vec3 t = p1 - p0;
	t -= n * dot(n, t);
	t = dot(t, t) > 1e-12 ? normalize(t) : normalize(cross(n, abs(n.x) < 0.9 ? vec3(1.0, 0.0, 0.0) : vec3(0.0, 0.0, 1.0)));
	vec3 b = cross(n, t);
	VERTEX = b0 * p0 + b1 * p1 + b2 * p2 + n * CUSTOM0.w;
	NORMAL = normalize(t * CUSTOM1.z + b * CUSTOM1.w + n * CUSTOM2.x);
	vec3 tangent = t * CUSTOM2.y + b * CUSTOM2.z + n * CUSTOM2.w;
	tangent -= NORMAL * dot(NORMAL, tangent);
	if (dot(tangent, tangent) > 1e-8) {
		TANGENT = normalize(tangent);
		BINORMAL = cross(NORMAL, TANGENT) * handedness;
	}
}
)";

void PhysXSkinnedCloth3D::free_shared() {
	hide_material.unref();
	render_shader.unref();
	follower_shader.unref();
	SkinnedClothSolverGPU::free_shared();
}

// What the render copy draws with: a copy of render_material (the user's own is shared by other cloths and never
// written to), or the built-in look with the source material's albedo and roughness; with the cloth inputs set.
void PhysXSkinnedCloth3D::_make_copy_material(MeshInstance3D *p_source) {
	if (copy_material.is_valid()) {
		copy_material->set_shader_parameter("cloth_positions", Variant());
		copy_material->set_shader_parameter("cloth_normals", Variant());
	}
	if (render_material.is_valid() && render_material->get_shader().is_valid()) {
		copy_material = render_material->duplicate();
	} else {
		if (render_shader.is_null()) {
			render_shader.instantiate();
			render_shader->set_code(CLOTH_RENDER_SHADER);
		}
		copy_material.instantiate();
		copy_material->set_shader(render_shader);
		Ref<BaseMaterial3D> src_mat = p_source ? p_source->get_active_material(surface) : Ref<Material>();
		if (src_mat.is_valid()) {
			copy_material->set_shader_parameter("albedo_texture", src_mat->get_texture(BaseMaterial3D::TEXTURE_ALBEDO));
			copy_material->set_shader_parameter("albedo_color", src_mat->get_albedo());
			copy_material->set_shader_parameter("roughness", src_mat->get_roughness());
		}
	}
	copy_material->set_shader_parameter("cloth_positions", pos_texture);
	copy_material->set_shader_parameter("cloth_normals", nrm_texture);
	copy_material->set_shader_parameter("texture_width", solver ? solver->get_texture_width() : 1);
	copy_material->set_shader_parameter("normal_sign", normal_sign);
	copy_material->set_shader_parameter("cloth_wetness", MAX(wet.wetness, 0.0f));
	wet_applied = wet.wetness;
	if (render_instance) {
		render_instance->set_surface_override_material(0, copy_material);
	}
}

void PhysXSkinnedCloth3D::set_render_material(const Ref<ShaderMaterial> &p_material) {
	render_material = p_material;
	// A built cloth swaps its look in place; the rest of the build doesn't depend on it.
	if (built) {
		_make_copy_material(ObjectDB::get_instance<MeshInstance3D>(source_id));
	}
}

MeshInstance3D *PhysXSkinnedCloth3D::get_render_instance() const {
	return built ? ObjectDB::get_instance<MeshInstance3D>(render_instance_id) : nullptr;
}

// The simulated surface is drawn by the render copy; the source's own copy of
// it is hidden. With other surfaces on the mesh (a body and its skirt in one
// MeshInstance3D, as imported characters often are), only that surface: an
// override material that draws nothing (no shadow either). The user's own
// override on it is put back when the cloth goes.
void PhysXSkinnedCloth3D::_hide_source(MeshInstance3D *p_source) {
	hid_source_node = false;
	hidden_surface = -1;
	saved_surface_override.unref();
	if (p_source->get_mesh().is_null() || p_source->get_mesh()->get_surface_count() <= 1) {
		p_source->set_visible(false);
		hid_source_node = true;
		return;
	}
	if (hide_material.is_null()) {
		Ref<Shader> shader;
		shader.instantiate();
		shader->set_code("shader_type spatial;\nrender_mode unshaded, depth_draw_never, cull_disabled;\nvoid fragment() {\n\tdiscard;\n}\n");
		hide_material.instantiate();
		hide_material->set_shader(shader);
	}
	hidden_surface = surface;
	saved_surface_override = p_source->get_surface_override_material(surface);
	p_source->set_surface_override_material(surface, hide_material);
}

void PhysXSkinnedCloth3D::_unhide_source(MeshInstance3D *p_source) {
	if (hid_source_node) {
		p_source->set_visible(true);
	} else if (hidden_surface >= 0 && p_source->get_mesh().is_valid() && hidden_surface < p_source->get_mesh()->get_surface_count()) {
		// Only if it's still ours (the user may have set their own since).
		if (p_source->get_surface_override_material(hidden_surface) == hide_material) {
			p_source->set_surface_override_material(hidden_surface, saved_surface_override);
		}
	}
	hid_source_node = false;
	hidden_surface = -1;
	saved_surface_override.unref();
}

void PhysXSkinnedCloth3D::_clear() {
	_disconnect_skeleton();
	MeshInstance3D *ri = ObjectDB::get_instance<MeshInstance3D>(render_instance_id);
	if (ri != nullptr) {
		ri->queue_free();
	}
	render_instance = nullptr;
	render_instance_id = ObjectID();
	_clear_followers();
	MeshInstance3D *source = ObjectDB::get_instance<MeshInstance3D>(source_id);
	if (source != nullptr) {
		_unhide_source(source);
	}
	// Let go of the solver's textures before it frees them, or the material
	// still binds them on its next update.
	if (copy_material.is_valid()) {
		copy_material->set_shader_parameter("cloth_positions", Variant());
		copy_material->set_shader_parameter("cloth_normals", Variant());
		copy_material.unref();
	}
	for (Ref<Texture2DRD> *tex : { &pos_texture, &nrm_texture }) {
		if (tex->is_valid()) {
			(*tex)->set_texture_rd_rid(RID());
			tex->unref();
		}
	}
	if (solver != nullptr) {
		memdelete(solver);
		solver = nullptr;
	}
	built = false;
	particle_count = 0;
	vertex_particles.clear();
}

bool PhysXSkinnedCloth3D::_find_physical_bone_shapes(Skeleton3D *p_skeleton) {
	// The skeleton's physical bones (Skeleton3D > Create Physical Skeleton in
	// the editor): every capsule, sphere or box CollisionShape3D on them,
	// fixed to its bone the same way the PhysicalBone3D follows it. Their
	// sizes, offsets and disabled state are re-read every frame
	// (_read_shape).
	for (int i = 0; i < p_skeleton->get_child_count(true); i++) {
		PhysicalBoneSimulator3D *sim = Object::cast_to<PhysicalBoneSimulator3D>(p_skeleton->get_child(i, true));
		if (sim == nullptr) {
			continue;
		}
		for (int j = 0; j < sim->get_child_count(); j++) {
			PhysicalBone3D *pb = Object::cast_to<PhysicalBone3D>(sim->get_child(j));
			if (pb == nullptr) {
				continue;
			}
			int bone = pb->get_bone_id();
			if (bone < 0) {
				bone = p_skeleton->find_bone(pb->get_bone_name());
			}
			if (bone < 0 || physical_bone_skip.has(p_skeleton->get_bone_name(bone))) {
				continue;
			}
			for (int k = 0; k < pb->get_child_count(); k++) {
				CollisionShape3D *cs = Object::cast_to<CollisionShape3D>(pb->get_child(k));
				if (cs == nullptr) {
					continue;
				}
				Capsule c;
				c.from_shape = true;
				c.bone_a = bone;
				c.bone_b = bone;
				c.body_id = pb->get_instance_id();
				c.shape_id = cs->get_instance_id();
				const Ref<Shape3D> shape = cs->get_shape();
				if (Object::cast_to<CapsuleShape3D>(shape.ptr()) == nullptr && Object::cast_to<SphereShape3D>(shape.ptr()) == nullptr && Object::cast_to<BoxShape3D>(shape.ptr()) == nullptr) {
					continue; // other shapes don't collide with the cloth
				}
				c.is_box = Object::cast_to<BoxShape3D>(shape.ptr()) != nullptr;
				_read_shape(c);
				int same = 0;
				for (const Capsule &o : capsules) {
					same += o.is_box == c.is_box;
				}
				const int cap = c.is_box ? SkinnedClothSolverGPU::MAX_BOXES : SkinnedClothSolverGPU::MAX_CAPSULES;
				if (same >= cap) {
					WARN_PRINT_ONCE(vformat("PhysXSkinnedCloth3D: more than %d %s on the physical bones; the rest are ignored.", cap, c.is_box ? "box shapes" : "capsule / sphere shapes"));
					continue;
				}
				capsules.push_back(c);
			}
		}
	}
	return !capsules.is_empty();
}

// The live size and placement of a physical-bone shape; false (and inactive)
// when it's gone, disabled or no longer a shape the cloth collides with.
bool PhysXSkinnedCloth3D::_read_shape(Capsule &r_c) {
	r_c.active = false;
	PhysicalBone3D *pb = ObjectDB::get_instance<PhysicalBone3D>(r_c.body_id);
	CollisionShape3D *cs = ObjectDB::get_instance<CollisionShape3D>(r_c.shape_id);
	if (pb == nullptr || cs == nullptr || cs->is_disabled() || cs->get_shape().is_null()) {
		return false;
	}
	const Transform3D local = pb->get_body_offset() * cs->get_transform();
	const Ref<Shape3D> shape = cs->get_shape();
	if (r_c.is_box) {
		const BoxShape3D *box = Object::cast_to<BoxShape3D>(shape.ptr());
		if (box == nullptr) {
			return false;
		}
		// The scale stays in the transform: the box's axes carry it.
		r_c.shape_local = local;
		r_c.half_extents = box->get_size() * 0.5f;
		r_c.active = true;
		return true;
	}
	const float sx = local.basis.get_column(0).length();
	const float sy = local.basis.get_column(1).length();
	float radius;
	r_c.half_length = 0.0f;
	if (const CapsuleShape3D *capsule = Object::cast_to<CapsuleShape3D>(shape.ptr())) {
		radius = capsule->get_radius();
		r_c.half_length = MAX(capsule->get_height() * 0.5f - radius, 0.0f) * sy;
	} else if (const SphereShape3D *sphere = Object::cast_to<SphereShape3D>(shape.ptr())) {
		radius = sphere->get_radius();
	} else {
		return false;
	}
	r_c.radius_a = radius * sx;
	r_c.radius_b = radius * sx;
	r_c.shape_local = local.orthonormalized();
	r_c.active = true;
	return true;
}

void PhysXSkinnedCloth3D::_find_capsules(Skeleton3D *p_skeleton) {
	capsules.clear();
	using_physical_bones = use_physical_bones && _find_physical_bone_shapes(p_skeleton);
	if (using_physical_bones) {
		return;
	}
	for (const CapsuleSpec &s : CAPSULE_SPECS) {
		Capsule c;
		c.bone_a = find_bone_any(p_skeleton, s.a);
		c.bone_b = find_bone_any(p_skeleton, s.b);
		if (c.bone_a < 0 || c.bone_b < 0) {
			continue;
		}
		c.radius_a = s.ra;
		c.radius_b = s.rb;
		capsules.push_back(c);
	}
}

void PhysXSkinnedCloth3D::_fit_capsules(Skeleton3D *p_skeleton, MeshInstance3D *p_body) {
	// Radii from the body itself: for each capsule, the body vertices skinned
	// mostly to its first bone, measured from the bone segment in the body's
	// bind space. A high percentile at each end, so the capsule wraps the
	// limb instead of its average.
	if (p_body == nullptr || p_body->get_mesh().is_null() || p_body->get_skin().is_null()) {
		return;
	}
	Ref<Skin> skin = p_body->get_skin();
	HashMap<int, int> bone_to_bind;
	for (int j = 0; j < skin->get_bind_count(); j++) {
		int bone = skin->get_bind_bone(j);
		if (bone < 0) {
			bone = p_skeleton->find_bone(skin->get_bind_name(j));
		}
		bone_to_bind[bone] = j;
	}
	Ref<Mesh> mesh = p_body->get_mesh();
	for (Capsule &c : capsules) {
		if (!bone_to_bind.has(c.bone_a) || !bone_to_bind.has(c.bone_b)) {
			continue;
		}
		const int bind_a = bone_to_bind[c.bone_a];
		// Bone heads in the body's bind (mesh) space.
		const Vector3 a = skin->get_bind_pose(bind_a).affine_inverse().origin;
		const Vector3 b = skin->get_bind_pose(bone_to_bind[c.bone_b]).affine_inverse().origin;
		const Vector3 ab = b - a;
		const float len2 = MAX(ab.length_squared(), 1e-8f);
		LocalVector<float> near_a, near_b;
		for (int s = 0; s < mesh->get_surface_count(); s++) {
			const Array arr = mesh->surface_get_arrays(s);
			const PackedVector3Array v = arr[Mesh::ARRAY_VERTEX];
			const PackedInt32Array bi = arr[Mesh::ARRAY_BONES];
			const PackedFloat32Array bw = arr[Mesh::ARRAY_WEIGHTS];
			if (v.is_empty() || bi.size() != bw.size() || bi.is_empty()) {
				continue;
			}
			const int per = bi.size() / v.size();
			for (int i = 0; i < v.size(); i++) {
				int best = -1;
				float best_w = 0.0f;
				for (int k = 0; k < per; k++) {
					if (bw[i * per + k] > best_w) {
						best_w = bw[i * per + k];
						best = bi[i * per + k];
					}
				}
				if (best != bind_a || best_w < 0.5f) {
					continue;
				}
				const float t = CLAMP((v[i] - a).dot(ab) / len2, 0.0f, 1.0f);
				const float d = v[i].distance_to(a + ab * t);
				(t < 0.5f ? near_a : near_b).push_back(d);
			}
		}
		auto percentile = [](LocalVector<float> &p_vals, float p_fallback) {
			if (p_vals.size() < 8) {
				return p_fallback;
			}
			p_vals.sort();
			return p_vals[(uint32_t)(p_vals.size() * 0.9f)];
		};
		c.radius_a = percentile(near_a, c.radius_a);
		c.radius_b = percentile(near_b, c.radius_b);
	}
}

MeshInstance3D *PhysXSkinnedCloth3D::get_source_mesh_instance() const {
	return Object::cast_to<MeshInstance3D>(get_node_or_null(mesh_instance_path));
}

PackedFloat32Array PhysXSkinnedCloth3D::compute_height_ramp() const {
	MeshInstance3D *source = get_source_mesh_instance();
	if (source == nullptr || source->get_mesh().is_null() || surface >= source->get_mesh()->get_surface_count()) {
		return PackedFloat32Array();
	}
	return _height_ramp(source->get_mesh()->surface_get_arrays(surface)[Mesh::ARRAY_VERTEX]);
}

PackedFloat32Array PhysXSkinnedCloth3D::_height_ramp(const PackedVector3Array &p_verts) const {
	PackedFloat32Array out;
	float min_y = 1e30f;
	for (const Vector3 &v : p_verts) {
		min_y = MIN(min_y, v.y);
	}
	const float span = MAX(pin_height - min_y, 1e-3f);
	out.resize(p_verts.size());
	for (int i = 0; i < p_verts.size(); i++) {
		out.set(i, CLAMP((pin_height - p_verts[i].y) / span, 0.0f, 1.0f) * max_distance);
	}
	return out;
}

PackedFloat32Array PhysXSkinnedCloth3D::get_effective_max_distances() const {
	MeshInstance3D *source = get_source_mesh_instance();
	if (source == nullptr || source->get_mesh().is_null() || surface >= source->get_mesh()->get_surface_count()) {
		return PackedFloat32Array();
	}
	return _effective_max_distances(source->get_mesh()->surface_get_arrays(surface));
}

PackedFloat32Array PhysXSkinnedCloth3D::_effective_max_distances(const Array &p_arrays) const {
	const PackedVector3Array verts = p_arrays[Mesh::ARRAY_VERTEX];
	const int vcount = verts.size();
	if (max_distances.size() == vcount) {
		PackedFloat32Array out = max_distances;
		for (int i = 0; i < vcount; i++) {
			out.set(i, MAX(out[i], 0.0f));
		}
		return out;
	}
	const PackedColorArray colors = p_arrays[Mesh::ARRAY_COLOR];
	if (use_vertex_color && colors.size() == vcount) {
		PackedFloat32Array out;
		out.resize(vcount);
		for (int i = 0; i < vcount; i++) {
			out.set(i, CLAMP(colors[i].r, 0.0f, 1.0f) * max_distance);
		}
		return out;
	}
	return _height_ramp(verts);
}

void PhysXSkinnedCloth3D::_try_build() {
	build_pending = false;
	_clear();
	MeshInstance3D *source = Object::cast_to<MeshInstance3D>(get_node_or_null(mesh_instance_path));
	ERR_FAIL_NULL_MSG(source, "PhysXSkinnedCloth3D: mesh_instance_path doesn't point to a MeshInstance3D.");
	Ref<ArrayMesh> mesh = source->get_mesh();
	ERR_FAIL_COND_MSG(mesh.is_null(), "PhysXSkinnedCloth3D: the MeshInstance3D has no ArrayMesh.");
	ERR_FAIL_INDEX(surface, mesh->get_surface_count());
	Skeleton3D *skeleton = Object::cast_to<Skeleton3D>(source->get_node_or_null(source->get_skeleton_path()));
	Ref<Skin> skin = source->get_skin();
	ERR_FAIL_COND_MSG(skeleton == nullptr || skin.is_null(), "PhysXSkinnedCloth3D: the mesh must be skinned to a Skeleton3D (with a Skin).");

	bind_bones.clear();
	bind_poses.clear();
	for (int j = 0; j < skin->get_bind_count(); j++) {
		int bone = skin->get_bind_bone(j);
		if (bone < 0) {
			bone = skeleton->find_bone(skin->get_bind_name(j));
		}
		bind_bones.push_back(bone);
		bind_poses.push_back(skin->get_bind_pose(j));
	}

	const Array arrays = mesh->surface_get_arrays(surface);
	const PackedVector3Array verts = arrays[Mesh::ARRAY_VERTEX];
	const PackedVector3Array normals = arrays[Mesh::ARRAY_NORMAL];
	const PackedInt32Array bones = arrays[Mesh::ARRAY_BONES];
	const PackedFloat32Array weights = arrays[Mesh::ARRAY_WEIGHTS];
	PackedInt32Array indices = arrays[Mesh::ARRAY_INDEX];
	const int vcount = verts.size();
	ERR_FAIL_COND_MSG(vcount == 0 || bones.is_empty() || weights.size() != bones.size(), "PhysXSkinnedCloth3D: the surface has no skinning data.");
	const int per_vertex = bones.size() / vcount;
	if (indices.is_empty()) {
		indices.resize(vcount);
		for (int i = 0; i < vcount; i++) {
			indices.set(i, i);
		}
	}

	// Max distance per render vertex: painted, vertex colour, or height ramp.
	const PackedFloat32Array vertex_max = _effective_max_distances(arrays);
	ERR_FAIL_COND_MSG(vertex_max.size() != vcount, "PhysXSkinnedCloth3D: couldn't work out the max distances.");

	// Weld split vertices (UV/normal seams) into particles.
	HashMap<Vector3i, int> weld;
	Vector<int> vertex_particle;
	vertex_particle.resize(vcount);
	Vector<int> particle_vertex; // first render vertex of each particle
	Vector<float> particle_max;
	for (int i = 0; i < vcount; i++) {
		const Vector3 &v = verts[i];
		const Vector3i key((int)Math::round(v.x * 1e5f), (int)Math::round(v.y * 1e5f), (int)Math::round(v.z * 1e5f));
		HashMap<Vector3i, int>::Iterator it = weld.find(key);
		int p;
		if (it) {
			p = it->value;
			particle_max.set(p, MIN(particle_max[p], vertex_max[i]));
		} else {
			p = particle_vertex.size();
			weld.insert(key, p);
			particle_vertex.push_back(i);
			particle_max.push_back(vertex_max[i]);
		}
		vertex_particle.set(i, p);
	}
	const int n = particle_vertex.size();

	PackedFloat32Array rest;
	rest.resize(n * 4);
	// Rest normal per particle: the welded vertices' normals averaged (seams
	// carry the same normal on both sides, hard edges get the average).
	PackedFloat32Array rest_normals;
	rest_normals.resize(n * 4);
	{
		Vector<Vector3> acc;
		acc.resize(n);
		Vector3 *aw = acc.ptrw();
		for (int i = 0; i < n; i++) {
			aw[i] = Vector3();
		}
		if (normals.size() == vcount) {
			for (int i = 0; i < vcount; i++) {
				aw[vertex_particle[i]] += normals[i];
			}
		}
		for (int p = 0; p < n; p++) {
			const Vector3 nn = acc[p].length_squared() > 1e-12f ? acc[p].normalized() : Vector3(0, 1, 0);
			rest_normals.set(p * 4 + 0, nn.x);
			rest_normals.set(p * 4 + 1, nn.y);
			rest_normals.set(p * 4 + 2, nn.z);
			rest_normals.set(p * 4 + 3, 0.0f);
		}
	}
	PackedInt32Array skin_idx;
	skin_idx.resize(n * 4);
	PackedFloat32Array skin_w;
	skin_w.resize(n * 4);
	for (int p = 0; p < n; p++) {
		const int v = particle_vertex[p];
		rest.set(p * 4 + 0, verts[v].x);
		rest.set(p * 4 + 1, verts[v].y);
		rest.set(p * 4 + 2, verts[v].z);
		rest.set(p * 4 + 3, particle_max[p]);
		// Strongest four influences, renormalised.
		int bi[4] = { 0, 0, 0, 0 };
		float bw[4] = { 0, 0, 0, 0 };
		for (int k = 0; k < per_vertex; k++) {
			const float w = weights[v * per_vertex + k];
			const int b = bones[v * per_vertex + k];
			for (int s = 0; s < 4; s++) {
				if (w > bw[s]) {
					for (int m = 3; m > s; m--) {
						bw[m] = bw[m - 1];
						bi[m] = bi[m - 1];
					}
					bw[s] = w;
					bi[s] = b;
					break;
				}
			}
		}
		const float sum = MAX(bw[0] + bw[1] + bw[2] + bw[3], 1e-6f);
		for (int s = 0; s < 4; s++) {
			skin_idx.set(p * 4 + s, CLAMP(bi[s], 0, MAX(bind_bones.size() - 1, 0)));
			skin_w.set(p * 4 + s, bw[s] / sum);
		}
	}

	// The garment as WORN, for the rest lengths: skinned on the skeleton's SHAPE -- each bone's rest rotation with its
	// current pose position + scale (body shapes, proportions, a scaled character), and the skeleton node's scale.
	// The solver works in world space; rest lengths straight from the mesh's bind-space vertices made a garment on a
	// scaled body (a thicker hip bone, a taller character) shorter than what it's skinned onto, so every free particle
	// was pulled up toward the pins -- the cloth curled up off the pinned line before it fell. The rotations stay at
	// rest so the pose the cloth happens to be built in (mid-walk, sitting) isn't baked into its lengths.
	Vector<Vector3> shaped;
	shaped.resize(n);
	{
		const int bone_count = skeleton->get_bone_count();
		Vector<Transform3D> shape_global;
		shape_global.resize(bone_count);
		Vector<uint8_t> done;
		done.resize(bone_count);
		done.fill(0);
		// Parents first (any order the skeleton stores them in).
		for (int b = 0; b < bone_count; b++) {
			LocalVector<int> chain;
			for (int c = b; c >= 0 && !done[c]; c = skeleton->get_bone_parent(c)) {
				chain.push_back(c);
			}
			for (int k = (int)chain.size() - 1; k >= 0; k--) {
				const int c = chain[k];
				const Transform3D local(Basis(skeleton->get_bone_rest(c).basis.get_rotation_quaternion(), skeleton->get_bone_pose_scale(c)),
						skeleton->get_bone_pose_position(c));
				const int parent = skeleton->get_bone_parent(c);
				shape_global.write[c] = parent >= 0 ? shape_global[parent] * local : local;
				done.write[c] = 1;
			}
		}
		const Basis node_basis = skeleton->get_global_transform().basis;
		LocalVector<Transform3D> mats;
		mats.resize(bind_bones.size());
		for (int j = 0; j < bind_bones.size(); j++) {
			const int bone = bind_bones[j];
			mats[j] = Transform3D(node_basis, Vector3()) * (bone >= 0 && bone < bone_count ? shape_global[bone] : Transform3D()) * bind_poses[j];
		}
		for (int p = 0; p < n; p++) {
			const Vector3 v(rest[p * 4], rest[p * 4 + 1], rest[p * 4 + 2]);
			Vector3 out;
			for (int s = 0; s < 4; s++) {
				const float w = skin_w[p * 4 + s];
				if (w > 0.0f && skin_idx[p * 4 + s] < (int)mats.size()) {
					out += mats[skin_idx[p * 4 + s]].xform(v) * w;
				}
			}
			shaped.write[p] = mats.is_empty() ? v : out;
		}
	}

	// Triangles in particle indices; edges with their opposite corners.
	LocalVector<Vector3i> tris;
	for (int t = 0; t + 2 < indices.size(); t += 3) {
		const int a = vertex_particle[indices[t]];
		const int b = vertex_particle[indices[t + 1]];
		const int c = vertex_particle[indices[t + 2]];
		if (a == b || b == c || a == c) {
			continue;
		}
		tris.push_back(Vector3i(a, b, c));
	}
	struct EdgeInfo {
		int opp0 = -1;
		int opp1 = -1;
	};
	HashMap<uint64_t, EdgeInfo> edges;
	auto edge_key = [](int a, int b) -> uint64_t {
		return ((uint64_t)MIN(a, b) << 32) | (uint64_t)MAX(a, b);
	};
	for (const Vector3i &t : tris) {
		const int c[3] = { t.x, t.y, t.z };
		for (int e = 0; e < 3; e++) {
			const uint64_t k = edge_key(c[e], c[(e + 1) % 3]);
			EdgeInfo *info = edges.getptr(k);
			if (info == nullptr) {
				EdgeInfo ni;
				ni.opp0 = c[(e + 2) % 3];
				edges.insert(k, ni);
			} else if (info->opp1 < 0) {
				info->opp1 = c[(e + 2) % 3];
			}
		}
	}
	struct Con {
		int a, b;
		float rest, k;
	};
	LocalVector<Con> cons;
	auto particle_pos = [&](int p) {
		return shaped[p];
	};
	auto add_con = [&](int a, int b, float k) {
		if (particle_max[a] <= 0.0f && particle_max[b] <= 0.0f) {
			return; // both follow the animation
		}
		cons.push_back({ a, b, float(particle_pos(a).distance_to(particle_pos(b))), k });
	};
	for (const KeyValue<uint64_t, EdgeInfo> &kv : edges) {
		add_con((int)(kv.key >> 32), (int)(kv.key & 0xffffffffu), 1.0f);
		if (kv.value.opp0 >= 0 && kv.value.opp1 >= 0 && kv.value.opp0 != kv.value.opp1) {
			add_con(kv.value.opp0, kv.value.opp1, bend_stiffness);
		}
	}

	// Colour the constraints so no two in a batch share a particle.
	LocalVector<uint64_t> used;
	used.resize(n);
	for (uint64_t &u : used) {
		u = 0;
	}
	LocalVector<int> colour;
	colour.resize(cons.size());
	int colors = 0;
	for (uint32_t i = 0; i < cons.size(); i++) {
		const uint64_t taken = used[cons[i].a] | used[cons[i].b];
		int c = 0;
		while (c < 63 && (taken & (1ull << c))) {
			c++;
		}
		colour[i] = c;
		used[cons[i].a] |= 1ull << c;
		used[cons[i].b] |= 1ull << c;
		colors = MAX(colors, c + 1);
	}
	PackedInt32Array batch_offsets;
	batch_offsets.resize(colors + 1);
	PackedFloat32Array con_data;
	con_data.resize(cons.size() * 4);
	{
		int write = 0;
		for (int c = 0; c < colors; c++) {
			batch_offsets.set(c, write);
			for (uint32_t i = 0; i < cons.size(); i++) {
				if (colour[i] != c) {
					continue;
				}
				con_data.set(write * 4 + 0, bits_as_float((uint32_t)cons[i].a));
				con_data.set(write * 4 + 1, bits_as_float((uint32_t)cons[i].b));
				con_data.set(write * 4 + 2, cons[i].rest);
				con_data.set(write * 4 + 3, cons[i].k);
				write++;
			}
		}
		batch_offsets.set(colors, write);
	}

	// Tethers: each free particle to its nearest pinned particle.
	LocalVector<int> pinned;
	for (int p = 0; p < n; p++) {
		if (particle_max[p] <= 0.0f) {
			pinned.push_back(p);
		}
	}
	PackedFloat32Array tethers;
	tethers.resize(n * 2);
	for (int p = 0; p < n; p++) {
		uint32_t anchor = 0xffffffffu;
		float best = 1e30f;
		if (particle_max[p] > 0.0f) {
			const Vector3 pp = particle_pos(p);
			for (int q : pinned) {
				const float d = pp.distance_squared_to(particle_pos(q));
				if (d < best) {
					best = d;
					anchor = (uint32_t)q;
				}
			}
		}
		tethers.set(p * 2 + 0, bits_as_float(anchor));
		tethers.set(p * 2 + 1, anchor == 0xffffffffu ? 0.0f : Math::sqrt(best));
	}

	// Triangle adjacency for normals: each particle's incident triangles as
	// the other two corners, in winding order.
	PackedInt32Array adj_offsets;
	adj_offsets.resize(n + 1);
	{
		LocalVector<int> counts;
		counts.resize(n);
		for (int &c : counts) {
			c = 0;
		}
		for (const Vector3i &t : tris) {
			counts[t.x]++;
			counts[t.y]++;
			counts[t.z]++;
		}
		int acc = 0;
		for (int p = 0; p < n; p++) {
			adj_offsets.set(p, acc);
			acc += counts[p];
		}
		adj_offsets.set(n, acc);
	}
	PackedInt32Array adj_pairs;
	adj_pairs.resize(adj_offsets[n] * 2);
	{
		LocalVector<int> fill;
		fill.resize(n);
		for (int p = 0; p < n; p++) {
			fill[p] = adj_offsets[p];
		}
		auto put = [&](int p, int o1, int o2) {
			adj_pairs.set(fill[p] * 2 + 0, o1);
			adj_pairs.set(fill[p] * 2 + 1, o2);
			fill[p]++;
		};
		for (const Vector3i &t : tris) {
			put(t.x, t.y, t.z);
			put(t.y, t.z, t.x);
			put(t.z, t.x, t.y);
		}
	}

	solver = memnew(SkinnedClothSolver);
	if (!solver->is_available()) {
		WARN_PRINT_ONCE(vformat("PhysXSkinnedCloth3D is off, garments follow their bones without being simulated: this device lacks %s.", solver->get_missing()));
		memdelete(solver);
		solver = nullptr;
		return;
	}
	solver->build(rest, rest_normals, skin_idx, skin_w, con_data, batch_offsets, tethers, adj_offsets, adj_pairs, bind_bones.size());
	particle_count = n;

	// Render copy: same surface, no skinning, CUSTOM0.x = particle index.
	Array render_arrays;
	render_arrays.resize(Mesh::ARRAY_MAX);
	render_arrays[Mesh::ARRAY_VERTEX] = verts;
	render_arrays[Mesh::ARRAY_NORMAL] = normals;
	render_arrays[Mesh::ARRAY_TEX_UV] = arrays[Mesh::ARRAY_TEX_UV];
	render_arrays[Mesh::ARRAY_INDEX] = indices;
	// The source's other attributes, for render_material (CUSTOM0 is the particle index, so its own can't come along).
	render_arrays[Mesh::ARRAY_TANGENT] = arrays[Mesh::ARRAY_TANGENT];
	render_arrays[Mesh::ARRAY_TEX_UV2] = arrays[Mesh::ARRAY_TEX_UV2];
	render_arrays[Mesh::ARRAY_COLOR] = arrays[Mesh::ARRAY_COLOR];
	uint64_t render_format = (uint64_t)Mesh::ARRAY_CUSTOM_R_FLOAT << Mesh::ARRAY_FORMAT_CUSTOM0_SHIFT;
	const uint64_t source_format = mesh->surface_get_format(surface);
	for (int c = 1; c < 4; c++) {
		if (arrays[Mesh::ARRAY_CUSTOM0 + c].get_type() != Variant::NIL) {
			render_arrays[Mesh::ARRAY_CUSTOM0 + c] = arrays[Mesh::ARRAY_CUSTOM0 + c];
			const int shift = Mesh::ARRAY_FORMAT_CUSTOM0_SHIFT + c * Mesh::ARRAY_FORMAT_CUSTOM_BITS;
			render_format |= source_format & ((uint64_t)RSE::ARRAY_FORMAT_CUSTOM_MASK << shift);
		}
	}
	PackedFloat32Array custom0;
	custom0.resize(vcount);
	vertex_particles.resize(vcount);
	for (int i = 0; i < vcount; i++) {
		custom0.set(i, (float)vertex_particle[i]);
		vertex_particles.set(i, vertex_particle[i]);
	}
	render_arrays[Mesh::ARRAY_CUSTOM0] = custom0;
	Ref<ArrayMesh> render_mesh;
	render_mesh.instantiate();
	render_mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, render_arrays, Array(), Dictionary(), render_format);

	// Our normals come from the triangle winding; match the source's sense.
	normal_sign = 1.0f;
	if (!tris.is_empty() && !normals.is_empty()) {
		const int i0 = indices[0], i1 = indices[1], i2 = indices[2];
		const Vector3 fn = (verts[i1] - verts[i0]).cross(verts[i2] - verts[i0]);
		normal_sign = fn.dot(normals[i0] + normals[i1] + normals[i2]) >= 0.0f ? 1.0f : -1.0f;
	}

	pos_texture.instantiate();
	pos_texture->set_texture_rd_rid(solver->get_position_texture_rd_rid());
	nrm_texture.instantiate();
	nrm_texture->set_texture_rd_rid(solver->get_normal_texture_rd_rid());

	// Drawn as an internal sibling of the source mesh with the same local
	// transform, in the source's space: it then moves exactly like the mesh it
	// replaces, physics interpolation included (a top-level node in world
	// space would lead the interpolated character by up to a tick).
	render_instance = memnew(MeshInstance3D);
	render_instance->set_mesh(render_mesh);
	_make_copy_material(source);
	render_instance->set_cast_shadows_setting(source->get_cast_shadows_setting());
	source->get_parent()->add_child(render_instance, false, INTERNAL_MODE_BACK);
	render_instance->set_transform(source->get_transform());
	float largest = 0.0f;
	for (int i = 0; i < vertex_max.size(); i++) {
		largest = MAX(largest, vertex_max[i]);
	}
	render_instance->set_custom_aabb(source->get_aabb().grow(largest + 0.25f));
	render_instance_id = render_instance->get_instance_id();
	_hide_source(source);
	_build_followers(source, verts, normals, indices, vertex_particle);

	source_id = source->get_instance_id();
	skeleton_id = skeleton->get_instance_id();
	_connect_skeleton(skeleton);
	_refresh_colliders();
	built = true;
}

// The body's colliders gathered again (on a build, or when what they're gathered from changes): nothing else of the
// build depends on them.
void PhysXSkinnedCloth3D::_refresh_colliders() {
	Skeleton3D *skeleton = ObjectDB::get_instance<Skeleton3D>(skeleton_id);
	if (skeleton == nullptr) {
		return;
	}
	prev_capsules.clear();
	prev_boxes.clear();
	_find_capsules(skeleton);
	if (!using_physical_bones) {
		_fit_capsules(skeleton, Object::cast_to<MeshInstance3D>(get_node_or_null(body_mesh_path)));
	}
	// The poses the colliders are placed from: captured every frame, here too so they're right before the next.
	for (Capsule &c : capsules) {
		c.bone_pose = skeleton->get_bone_global_pose(c.bone_a);
		if (!c.from_shape) {
			c.end_pose = skeleton->get_bone_global_pose(c.bone_b).origin;
		}
	}
}

void PhysXSkinnedCloth3D::_capture_pose(Skeleton3D *p_skeleton) {
	// The skeleton where it's DRAWN: with physics interpolation the body moves on physics ticks and is drawn smoothly in
	// between — the tick transform jumps once per tick (2.3 cm at a walk, 60 Hz) and sits still on the frames between,
	// which yanked the cloth ~60 times a second against the smooth body you see (the jitter while moving).
	captured_poses.resize(bind_bones.size());
	for (int j = 0; j < bind_bones.size(); j++) {
		const int bone = bind_bones[j];
		const Transform3D bone_pose = bone >= 0 ? p_skeleton->get_bone_global_pose(bone) : Transform3D();
		captured_poses.write[j] = bone_pose * bind_poses[j];
	}
	// Where each collider's bone is this frame (the modifiers' pose is only
	// readable now).
	for (Capsule &c : capsules) {
		c.bone_pose = p_skeleton->get_bone_global_pose(c.bone_a);
		if (!c.from_shape) {
			c.end_pose = p_skeleton->get_bone_global_pose(c.bone_b).origin;
		}
	}
	_place_capture(p_skeleton);
	has_capture = true;
}

// The captured pose where the skeleton is now, then the colliders from it.
void PhysXSkinnedCloth3D::_place_capture(Skeleton3D *p_skeleton) {
	skeleton_xform = p_skeleton->get_global_transform_interpolated();
	captured_bones.resize(MAX(captured_poses.size(), 1) * 16);
	float *bw = captured_bones.ptrw();
	for (int j = 0; j < captured_poses.size(); j++) {
		put_mat4(bw + j * 16, skeleton_xform * captured_poses[j]);
	}
	_pack_colliders();
}

// The colliders, from each one's bone as last captured and its shape as it is
// now: a physical bone's shape is re-read every time (its size, placement and
// disabled state apply live, even while the skeleton holds still).
void PhysXSkinnedCloth3D::_pack_colliders() {
	int n_caps = 0;
	int n_boxes = 0;
	for (const Capsule &c : capsules) {
		if (collide_with_body) {
			(c.is_box ? n_boxes : n_caps)++;
		}
	}
	const int n_script = MIN(script_capsules.size(), MAX(SkinnedClothSolverGPU::MAX_CAPSULES - n_caps, 0));
	if (n_script < script_capsules.size()) {
		WARN_PRINT_ONCE(vformat("PhysXSkinnedCloth3D: more than %d capsules / spheres with the script's; the rest are ignored.", SkinnedClothSolverGPU::MAX_CAPSULES));
	}
	captured_capsules.resize((n_caps + n_script) * 8);
	captured_boxes.resize(n_boxes * 16);
	float *cw = captured_capsules.ptrw();
	float *xw = captured_boxes.ptrw();
	for (Capsule &c : capsules) {
		if (!collide_with_body) {
			break;
		}
		if (c.from_shape) {
			_read_shape(c);
		}
		const Transform3D bone_world = skeleton_xform * c.bone_pose;
		// Where the PhysicalBone3D puts its shape: bone pose * body offset.
		const Transform3D x = c.from_shape ? bone_world * c.shape_local : Transform3D();
		if (c.is_box) {
			const Vector3 o = x.origin;
			xw[0] = o.x;
			xw[1] = o.y;
			xw[2] = o.z;
			xw[3] = c.active ? 1.0f : 0.0f;
			for (int j = 0; j < 3; j++) {
				const Vector3 axis = x.basis.get_column(j) * (c.half_extents[j] * collision_radius_scale);
				xw[4 + j * 4 + 0] = axis.x;
				xw[4 + j * 4 + 1] = axis.y;
				xw[4 + j * 4 + 2] = axis.z;
				xw[4 + j * 4 + 3] = 0.0f;
			}
			xw += 16;
			continue;
		}
		Vector3 a;
		Vector3 b;
		const float scale = collision_radius_scale;
		if (c.from_shape) {
			a = x.xform(Vector3(0, -c.half_length, 0));
			b = x.xform(Vector3(0, c.half_length, 0));
		} else {
			a = bone_world.origin;
			b = skeleton_xform.xform(c.end_pose);
		}
		// A disabled shape: a radius that keeps nothing out.
		const float off = c.active ? 0.0f : -1e6f;
		cw[0] = a.x;
		cw[1] = a.y;
		cw[2] = a.z;
		cw[3] = c.radius_a * scale + off;
		cw[4] = b.x;
		cw[5] = b.y;
		cw[6] = b.z;
		cw[7] = c.radius_b * scale + off;
		cw += 8;
	}
	for (int i = 0; i < n_script; i++) {
		const ScriptCapsule &s = script_capsules[i];
		cw[0] = s.a.x;
		cw[1] = s.a.y;
		cw[2] = s.a.z;
		cw[3] = s.radius_a;
		cw[4] = s.b.x;
		cw[5] = s.b.y;
		cw[6] = s.b.z;
		cw[7] = s.radius_b;
		cw += 8;
	}
}

void PhysXSkinnedCloth3D::_advance(double p_delta) {
	MeshInstance3D *source = ObjectDB::get_instance<MeshInstance3D>(source_id);
	if (source == nullptr || solver == nullptr || !has_capture) {
		return;
	}
	PackedFloat32Array capsule_data;
	PackedFloat32Array box_data;
	// The body's colliders only with collide_with_body (see _pack_colliders); the script's capsules always.
	// This frame's capsule ends, after last frame's: the solver blends
	// between them across the substeps, so a fast leg sweeps through the
	// substeps instead of jumping through the cloth once per frame.
	if (prev_capsules.size() != captured_capsules.size()) {
		prev_capsules = captured_capsules;
	}
	const int n_caps = captured_capsules.size() / 8;
	capsule_data.resize(n_caps * 16);
	float *dw = capsule_data.ptrw();
	for (int c = 0; c < n_caps; c++) {
		memcpy(dw + c * 16, prev_capsules.ptr() + c * 8, 8 * sizeof(float));
		memcpy(dw + c * 16 + 8, captured_capsules.ptr() + c * 8, 8 * sizeof(float));
	}
	prev_capsules = captured_capsules;
	if (prev_boxes.size() != captured_boxes.size()) {
		prev_boxes = captured_boxes;
	}
	const int n_boxes = captured_boxes.size() / 16;
	box_data.resize(n_boxes * 32);
	float *bw = box_data.ptrw();
	for (int c = 0; c < n_boxes; c++) {
		memcpy(bw + c * 32, prev_boxes.ptr() + c * 16, 16 * sizeof(float));
		memcpy(bw + c * 32 + 16, captured_boxes.ptr() + c * 16, 16 * sizeof(float));
	}
	prev_boxes = captured_boxes;

	_update_wetness((float)p_delta);
	// Wet: the fabric weighs (1 + water_capacity w) as much, so the same push (extra_acceleration: wind, force
	// fields) moves it less; the water film holds it to the body (a slight drive toward the skinned pose, more
	// friction on the colliders) and damps its swing.
	const float w = wet.effective();
	SkinnedClothSolver::Settings s;
	s.stiffness = stiffness;
	s.damping = 1.0f - (1.0f - damping) * (1.0f - 0.3f * w);
	s.thickness = thickness;
	s.backstop = backstop;
	s.animation_drive = animation_drive + (1.0f - animation_drive) * 0.002f * w;
	s.friction = s.friction + (1.0f - s.friction) * 0.6f * w;
	s.gravity = get_effective_gravity() - extra_acceleration * (water_capacity * w / (1.0f + water_capacity * w));
	s.self_collision_thickness = self_collision ? self_collision_thickness : 0.0f;
	// Under water (wading, docs/ideas/physx.md "River current drags clothing"): woven fibre is denser than water
	// (cotton 1.54, polyester 1.38, wool 1.31 g/cm3), so soaked fabric keeps about 30% of its weight; the current
	// drags it at Morison's 0.5 rho Cd |u| per its areal mass (Cd about 1.2 for a sheet across the flow), the
	// speed relative to the fabric taken as the current's plus a little for its own sway.
	if (wet.water_surface > -1.0e8f) {
		const float areal = fabric_density * (1.0f + water_capacity);
		s.water_height = wet.water_surface;
		s.water_flow = wet.water_flow;
		s.water_drag = MIN(0.5f * 1000.0f * 1.2f * (wet.water_flow.length() + 0.1f) / MAX(areal, 0.05f), 200.0f);
		s.water_gravity = 0.3f;
	}
	s.output_xform = source->get_global_transform_interpolated().affine_inverse(); // (as drawn — matches the capture)
	solver->step(captured_bones, capsule_data, box_data, p_delta, substeps, s);

	MeshInstance3D *ri = ObjectDB::get_instance<MeshInstance3D>(render_instance_id);
	if (ri != nullptr && ri->get_transform() != source->get_transform()) {
		ri->set_transform(source->get_transform());
	}
	last_step_frame = Engine::get_singleton()->get_process_frames();
}

// One step over the game time not yet simulated (clamped: a long hitch doesn't explode the cloth).
void PhysXSkinnedCloth3D::_step() {
	const double dt = MIN(pending_delta, 0.1);
	pending_delta = 0.0;
	if (dt <= 0.0) {
		return;
	}
	_advance(dt);
}

// A frame the skeleton didn't update in (a still pose, possibly still moving through the world): one step on the last
// capture, placed where the skeleton is now. Runs deferred, after any skeleton update this frame would have stepped.
void PhysXSkinnedCloth3D::_late_step() {
	if (!built || !simulating || last_step_frame == Engine::get_singleton()->get_process_frames()) {
		return;
	}
	Skeleton3D *skeleton = ObjectDB::get_instance<Skeleton3D>(skeleton_id);
	if (skeleton != nullptr) {
		_place_capture(skeleton); // also re-reads the physical bones' shapes, which may have changed meanwhile
	}
	_step();
}

void PhysXSkinnedCloth3D::_on_skeleton_updated() {
	// The modifiers' pose is live now (and only now): capture it, step on it.
	Skeleton3D *skeleton = ObjectDB::get_instance<Skeleton3D>(skeleton_id);
	if (!built || skeleton == nullptr) {
		return;
	}
	_capture_pose(skeleton);
	if (simulating && last_step_frame != Engine::get_singleton()->get_process_frames()) {
		_step();
	}
}

void PhysXSkinnedCloth3D::_connect_skeleton(Skeleton3D *p_skeleton) {
	_disconnect_skeleton();
	if (p_skeleton == nullptr) {
		return;
	}
	const Callable cb = callable_mp(this, &PhysXSkinnedCloth3D::_on_skeleton_updated);
	if (!p_skeleton->is_connected(SceneStringName(skeleton_updated), cb)) {
		p_skeleton->connect(SceneStringName(skeleton_updated), cb);
	}
	connected_skeleton_id = p_skeleton->get_instance_id();
}

void PhysXSkinnedCloth3D::_disconnect_skeleton() {
	Skeleton3D *sk = ObjectDB::get_instance<Skeleton3D>(connected_skeleton_id);
	if (sk != nullptr) {
		const Callable cb = callable_mp(this, &PhysXSkinnedCloth3D::_on_skeleton_updated);
		if (sk->is_connected(SceneStringName(skeleton_updated), cb)) {
			sk->disconnect(SceneStringName(skeleton_updated), cb);
		}
	}
	connected_skeleton_id = ObjectID();
	has_capture = false;
	pending_delta = 0.0;
}

Array PhysXSkinnedCloth3D::get_body_capsules() const {
	Array out;
	Skeleton3D *skeleton = ObjectDB::get_instance<Skeleton3D>(skeleton_id);
	for (const Capsule &c : capsules) {
		if (!collide_with_body) {
			break;
		}
		Dictionary d;
		d["bone_a"] = skeleton != nullptr ? skeleton->get_bone_name(c.bone_a) : String();
		d["bone_b"] = skeleton != nullptr ? skeleton->get_bone_name(c.bone_b) : String();
		d["radius_a"] = c.radius_a * collision_radius_scale;
		d["radius_b"] = c.radius_b * collision_radius_scale;
		d["from_physical_bone"] = c.from_shape;
		d["from_script"] = false;
		d["box"] = c.is_box;
		if (c.is_box) {
			d["size"] = c.half_extents * 2.0f * collision_radius_scale;
		}
		out.push_back(d);
	}
	for (const ScriptCapsule &s : script_capsules) {
		Dictionary d;
		d["a"] = s.a;
		d["b"] = s.b;
		d["radius_a"] = s.radius_a;
		d["radius_b"] = s.radius_b;
		d["from_physical_bone"] = false;
		d["from_script"] = true;
		d["box"] = false;
		out.push_back(d);
	}
	return out;
}

void PhysXSkinnedCloth3D::rebuild() {
	if (is_inside_tree() && !Engine::get_singleton()->is_editor_hint()) {
		build_pending = true;
	}
}

void PhysXSkinnedCloth3D::reset() {
	if (solver != nullptr) {
		solver->reset();
	}
}

void PhysXSkinnedCloth3D::set_mesh_instance_path(const NodePath &p_path) {
	mesh_instance_path = p_path;
	rebuild();
}

void PhysXSkinnedCloth3D::set_body_mesh_path(const NodePath &p_path) {
	body_mesh_path = p_path;
	rebuild();
}

void PhysXSkinnedCloth3D::set_surface(int p_surface) {
	surface = MAX(p_surface, 0);
	rebuild();
}

void PhysXSkinnedCloth3D::set_max_distances(const PackedFloat32Array &p_distances) {
	max_distances = p_distances;
	rebuild();
}

void PhysXSkinnedCloth3D::set_pin_height(float p_height) {
	pin_height = p_height;
	rebuild();
}

void PhysXSkinnedCloth3D::set_max_distance(float p_distance) {
	max_distance = MAX(p_distance, 0.0f);
	rebuild();
}

void PhysXSkinnedCloth3D::set_use_vertex_color(bool p_enabled) {
	use_vertex_color = p_enabled;
	rebuild();
}

void PhysXSkinnedCloth3D::set_substeps(int p_substeps) {
	substeps = CLAMP(p_substeps, 1, 64);
}

void PhysXSkinnedCloth3D::set_stiffness(float p_stiffness) {
	stiffness = CLAMP(p_stiffness, 0.0f, 1.0f);
}

void PhysXSkinnedCloth3D::set_bend_stiffness(float p_stiffness) {
	bend_stiffness = CLAMP(p_stiffness, 0.0f, 1.0f);
	rebuild();
}

void PhysXSkinnedCloth3D::set_damping(float p_damping) {
	damping = CLAMP(p_damping, 0.0f, 1.0f);
}

void PhysXSkinnedCloth3D::set_thickness(float p_thickness) {
	thickness = MAX(p_thickness, 0.0f);
}

void PhysXSkinnedCloth3D::set_self_collision(bool p_enabled) {
	self_collision = p_enabled;
}

void PhysXSkinnedCloth3D::set_self_collision_thickness(float p_thickness) {
	self_collision_thickness = MAX(p_thickness, 0.001f);
}

void PhysXSkinnedCloth3D::set_wetness(float p_wetness) {
	wet.wetness = CLAMP(p_wetness, 0.0f, 1.0f);
	if (copy_material.is_valid()) {
		_set_cloth_param("cloth_wetness", wet.wetness);
		wet_applied = wet.wetness;
	}
}

// Rain caught, held and dried (ClothWetness). A garment on a moving body faces every way: its catch is taken as a
// vertical cylinder's (rain through its projected width at the drops' slant, spread over pi times that width of
// fabric) for 85% of the fabric, and the shoulders' and hood's horizontal share, ~15%, catching all that falls on it.
void PhysXSkinnedCloth3D::_update_wetness(float p_delta) {
	MeshInstance3D *ri = ObjectDB::get_instance<MeshInstance3D>(render_instance_id);
	if (ri == nullptr) {
		return;
	}
	const AABB box = ri->get_global_transform().xform(ri->get_aabb());
	Vector3 wind;
	if (const WorldWeather *wm = WorldContracts::weather(); wm->has_provider()) {
		wind = wm->wind_at(box.get_center());
	}
	bool update_catch = false;
	wet.step(this, box, wind, p_delta, fabric_density * water_capacity, weather_wetting, update_catch);
	if (update_catch) {
		const float u = Vector2(wind.x, wind.z).length();
		const float sigma = 0.3f * u + 0.5f;
		const float slant = Math::sqrt(u * u + sigma * sigma) / ClothWetness::DROP_SPEED;
		wet.rain_catch = 0.15f + 0.85f * slant / Math::PI;
	}
	if (copy_material.is_valid() && (Math::abs(wet.wetness - wet_applied) > 0.01f || (wet.wetness == 0.0f && wet_applied != 0.0f))) {
		_set_cloth_param("cloth_wetness", wet.wetness);
		wet_applied = wet.wetness;
	}
	if (copy_material.is_valid() && (wet.wade_wet > 0.0f || wade_applied > 0.0f)) {
		_set_cloth_param("cloth_wade_line", wet.wade_line);
		_set_cloth_param("cloth_wade_wet", wet.wade_wet);
		wade_applied = wet.wade_wet;
	}
}

Vector3 PhysXSkinnedCloth3D::get_effective_gravity() const {
	Vector3 g = fixed_gravity;
	if (use_world_gravity && is_inside_tree()) {
		const Ref<World3D> w = const_cast<PhysXSkinnedCloth3D *>(this)->get_world_3d();
		if (w.is_valid()) {
			const RID space = w->get_space();
			PhysicsServer3D *ps = PhysicsServer3D::get_singleton();
			const float mag = ps->area_get_param(space, PhysicsServer3D::AREA_PARAM_GRAVITY);
			const Vector3 dir = ps->area_get_param(space, PhysicsServer3D::AREA_PARAM_GRAVITY_VECTOR);
			g = dir * mag;
		}
	}
	return g + extra_acceleration;
}

void PhysXSkinnedCloth3D::set_animation_drive(float p_drive) {
	animation_drive = CLAMP(p_drive, 0.0f, 1.0f);
}

void PhysXSkinnedCloth3D::set_backstop(float p_distance) {
	backstop = p_distance;
}

void PhysXSkinnedCloth3D::set_collide_with_body(bool p_enabled) {
	collide_with_body = p_enabled;
}

void PhysXSkinnedCloth3D::set_collision_radius_scale(float p_scale) {
	collision_radius_scale = MAX(p_scale, 0.01f);
}

void PhysXSkinnedCloth3D::set_use_physical_bones(bool p_enabled) {
	use_physical_bones = p_enabled;
	if (built) {
		_refresh_colliders();
	}
}

void PhysXSkinnedCloth3D::set_physical_bone_skip(const PackedStringArray &p_bones) {
	physical_bone_skip = p_bones;
	if (built) {
		_refresh_colliders();
	}
}

void PhysXSkinnedCloth3D::set_body_capsules(const Array &p_capsules) {
	script_capsules.clear();
	for (int i = 0; i < p_capsules.size(); i++) {
		const Dictionary d = p_capsules[i];
		ERR_CONTINUE_MSG(!d.has("a") || !d.has("b"), "PhysXSkinnedCloth3D: a body capsule needs \"a\" and \"b\" (its ends, world space).");
		ScriptCapsule s;
		s.a = d["a"];
		s.b = d["b"];
		const float r = d.get("radius", 0.0f);
		s.radius_a = d.get("radius_a", r);
		s.radius_b = d.get("radius_b", r);
		script_capsules.push_back(s);
	}
}

void PhysXSkinnedCloth3D::_set_cloth_param(const StringName &p_name, const Variant &p_value) {
	if (copy_material.is_valid()) {
		copy_material->set_shader_parameter(p_name, p_value);
	}
	for (Follower &f : follower_copies) {
		for (Ref<ShaderMaterial> &m : f.materials) {
			m->set_shader_parameter(p_name, p_value);
		}
	}
}

void PhysXSkinnedCloth3D::set_followers(const TypedArray<NodePath> &p_followers) {
	followers = p_followers;
	rebuild();
}

void PhysXSkinnedCloth3D::set_auto_followers(bool p_enabled) {
	auto_followers = p_enabled;
	rebuild();
}

TypedArray<MeshInstance3D> PhysXSkinnedCloth3D::get_follower_instances() const {
	TypedArray<MeshInstance3D> out;
	for (const Follower &f : follower_copies) {
		if (MeshInstance3D *mi = ObjectDB::get_instance<MeshInstance3D>(f.instance_id)) {
			out.push_back(mi);
		}
	}
	return out;
}

// What follows: the followers listed, and (auto_followers) every MeshInstance3D under the source's parent whose
// metadata says it follows the source by name: meta "follow", or "follow" in its glTF extras (meta "extras").
Vector<MeshInstance3D *> PhysXSkinnedCloth3D::_find_followers(MeshInstance3D *p_source) const {
	Vector<MeshInstance3D *> out;
	for (int i = 0; i < followers.size(); i++) {
		MeshInstance3D *mi = Object::cast_to<MeshInstance3D>(get_node_or_null(followers[i]));
		if (mi && mi != p_source && !out.has(mi)) {
			out.push_back(mi);
		}
	}
	if (auto_followers && p_source->get_parent()) {
		const String name = p_source->get_name();
		Vector<Node *> stack;
		stack.push_back(p_source->get_parent());
		while (!stack.is_empty()) {
			Node *n = stack[stack.size() - 1];
			stack.remove_at(stack.size() - 1);
			for (int i = 0; i < n->get_child_count(false); i++) {
				stack.push_back(n->get_child(i, false));
			}
			MeshInstance3D *mi = Object::cast_to<MeshInstance3D>(n);
			if (!mi || mi == p_source || out.has(mi)) {
				continue;
			}
			String follow;
			if (mi->has_meta("follow")) {
				follow = mi->get_meta("follow");
			} else if (mi->has_meta("extras")) {
				const Dictionary extras = mi->get_meta("extras");
				follow = extras.get("follow", String());
			}
			if (!follow.is_empty() && follow == name) {
				out.push_back(mi);
			}
		}
	}
	return out;
}

void PhysXSkinnedCloth3D::_clear_followers() {
	for (Follower &f : follower_copies) {
		for (Ref<ShaderMaterial> &m : f.materials) {
			m->set_shader_parameter("cloth_positions", Variant());
			m->set_shader_parameter("cloth_normals", Variant());
		}
		if (MeshInstance3D *mi = ObjectDB::get_instance<MeshInstance3D>(f.instance_id)) {
			mi->queue_free();
		}
		if (MeshInstance3D *src = ObjectDB::get_instance<MeshInstance3D>(f.source_id)) {
			src->set_visible(f.was_visible);
		}
	}
	follower_copies.clear();
}

// Mesh-to-mesh skinning (NVIDIA APEX Clothing's render meshes skinned to the simulation mesh; Unreal's Chaos Cloth
// skins its render sections the same way): each follower vertex bound once, at build, to the nearest triangle of the
// simulated surface in its rest pose, then placed every frame on the GPU from the particles (FOLLOWER_VERTEX), so it
// moves with the fabric however the fabric moves. The nearest triangle is found through a uniform grid over the
// triangles' bounds, searched in growing rings.
void PhysXSkinnedCloth3D::_build_followers(MeshInstance3D *p_source, const PackedVector3Array &p_verts, const PackedVector3Array &p_normals,
		const PackedInt32Array &p_indices, const Vector<int> &p_vertex_particle) {
	_clear_followers();
	const Vector<MeshInstance3D *> list = _find_followers(p_source);
	const int tri_count = p_indices.size() / 3;
	if (list.is_empty() || tri_count == 0) {
		return;
	}
	// The grid: cells about twice the mean edge.
	float edge = 0.0f;
	AABB bounds(p_verts[p_indices[0]], Vector3());
	for (int t = 0; t < tri_count; t++) {
		const Vector3 &a = p_verts[p_indices[t * 3]];
		const Vector3 &b = p_verts[p_indices[t * 3 + 1]];
		const Vector3 &c = p_verts[p_indices[t * 3 + 2]];
		edge += float(a.distance_to(b) + b.distance_to(c) + c.distance_to(a)) / 3.0f;
		bounds.expand_to(a);
		bounds.expand_to(b);
		bounds.expand_to(c);
	}
	const float cell = MAX(2.0f * edge / float(tri_count), 0.01f);
	HashMap<Vector3i, LocalVector<int>> grid;
	auto cell_of = [&](const Vector3 &p) {
		return Vector3i(int(Math::floor(p.x / cell)), int(Math::floor(p.y / cell)), int(Math::floor(p.z / cell)));
	};
	for (int t = 0; t < tri_count; t++) {
		AABB box(p_verts[p_indices[t * 3]], Vector3());
		box.expand_to(p_verts[p_indices[t * 3 + 1]]);
		box.expand_to(p_verts[p_indices[t * 3 + 2]]);
		const Vector3i lo = cell_of(box.position);
		const Vector3i hi = cell_of(box.position + box.size);
		for (int z = lo.z; z <= hi.z; z++) {
			for (int y = lo.y; y <= hi.y; y++) {
				for (int x = lo.x; x <= hi.x; x++) {
					grid[Vector3i(x, y, z)].push_back(t);
				}
			}
		}
	}
	const int max_ring = int(Math::ceil(bounds.get_longest_axis_size() / cell)) + 2;
	const bool has_normals = p_normals.size() == p_verts.size();

	if (follower_shader.is_null()) {
		String code = CLOTH_RENDER_SHADER;
		const int v0 = code.find("void vertex()");
		const int v1 = code.find("void fragment()");
		code = code.substr(0, v0) + String(FOLLOWER_VERTEX).trim_prefix("\n") + "\n" + code.substr(v1);
		follower_shader.instantiate();
		follower_shader->set_code(code);
	}
	const Transform3D to_source_inv = p_source->get_global_transform().affine_inverse();

	for (MeshInstance3D *src : list) {
		Ref<Mesh> fm = src->get_mesh();
		if (fm.is_null()) {
			continue;
		}
		// The follower's rest vertices in the source mesh's space.
		const Transform3D to_src = to_source_inv * src->get_global_transform();
		const Basis nrm_basis = to_src.basis.inverse().transposed();
		Ref<ArrayMesh> out_mesh;
		out_mesh.instantiate();
		Follower f;
		for (int si = 0; si < fm->get_surface_count(); si++) {
			const Array arrays = fm->surface_get_arrays(si);
			const PackedVector3Array fv = arrays[Mesh::ARRAY_VERTEX];
			const PackedVector3Array fn = arrays[Mesh::ARRAY_NORMAL];
			const PackedFloat32Array ft = arrays[Mesh::ARRAY_TANGENT];
			const int vc = fv.size();
			if (vc == 0) {
				continue;
			}
			PackedFloat32Array c0, c1, c2;
			c0.resize(vc * 4);
			c1.resize(vc * 4);
			c2.resize(vc * 4);
			PackedVector3Array out_v;
			PackedVector3Array out_n;
			PackedFloat32Array out_t;
			out_v.resize(vc);
			out_n.resize(vc);
			if (ft.size() == vc * 4) {
				out_t.resize(vc * 4);
			}
			for (int i = 0; i < vc; i++) {
				const Vector3 p = to_src.xform(fv[i]);
				// Nearest triangle: rings of cells until the best found is nearer than the ring.
				int best = -1;
				real_t best_d2 = Math::INF;
				Vector3 best_q;
				const Vector3i c = cell_of(p);
				for (int r = 0; r <= max_ring; r++) {
					if (best >= 0 && (r - 1) * cell > Math::sqrt(best_d2)) {
						break;
					}
					for (int z = -r; z <= r; z++) {
						for (int y = -r; y <= r; y++) {
							for (int x = -r; x <= r; x++) {
								if (MAX(Math::abs(x), MAX(Math::abs(y), Math::abs(z))) != r) {
									continue;
								}
								const LocalVector<int> *ts = grid.getptr(c + Vector3i(x, y, z));
								if (!ts) {
									continue;
								}
								for (int t : *ts) {
									const Face3 face(p_verts[p_indices[t * 3]], p_verts[p_indices[t * 3 + 1]], p_verts[p_indices[t * 3 + 2]]);
									const Vector3 q = face.get_closest_point_to(p);
									const real_t d2 = q.distance_squared_to(p);
									if (d2 < best_d2) {
										best_d2 = d2;
										best = t;
										best_q = q;
									}
								}
							}
						}
					}
				}
				if (best < 0) {
					best = 0;
					best_q = p_verts[p_indices[0]];
				}
				const int ia = p_indices[best * 3], ib = p_indices[best * 3 + 1], ic = p_indices[best * 3 + 2];
				const Vector3 &a = p_verts[ia];
				const Vector3 &b = p_verts[ib];
				const Vector3 &cc = p_verts[ic];
				const Vector3 bc = Geometry3D::triangle_get_barycentric_coords(a, b, cc, best_q);
				// The frame as the shader builds it: the interpolated normal, the first edge made orthogonal to it.
				Vector3 n;
				if (has_normals) {
					n = p_normals[ia] * bc.x + p_normals[ib] * bc.y + p_normals[ic] * bc.z;
				}
				if (n.length_squared() < 1e-12f) {
					n = (b - a).cross(cc - a) * normal_sign;
				}
				n = n.length_squared() > 1e-12f ? n.normalized() : Vector3(0, 1, 0);
				Vector3 tt = (b - a) - n * n.dot(b - a);
				tt = tt.length_squared() > 1e-12f ? tt.normalized() : n.cross(Math::abs(n.x) < 0.9f ? Vector3(1, 0, 0) : Vector3(0, 0, 1)).normalized();
				const Vector3 bt = n.cross(tt);
				const Vector3 base = a * bc.x + b * bc.y + cc * bc.z;
				const float off = float(n.dot(p - base));
				// What the offset along the normal leaves (a vertex beyond the triangle's edge) goes into the
				// barycentrics' plane: the nearest point is on the triangle, so the rest is along the normal.
				const Vector3 vn = fn.size() == vc ? (nrm_basis.xform(fn[i])).normalized() : n;
				Vector3 vt = tt;
				if (out_t.size()) {
					vt = to_src.basis.xform(Vector3(ft[i * 4], ft[i * 4 + 1], ft[i * 4 + 2])).normalized();
				}
				const int pa = p_vertex_particle[ia], pb = p_vertex_particle[ib], pc = p_vertex_particle[ic];
				c0.set(i * 4 + 0, float(pa));
				c0.set(i * 4 + 1, float(pb));
				c0.set(i * 4 + 2, float(pc));
				c0.set(i * 4 + 3, off);
				c1.set(i * 4 + 0, float(bc.y));
				c1.set(i * 4 + 1, float(bc.z));
				c1.set(i * 4 + 2, float(vn.dot(tt)));
				c1.set(i * 4 + 3, float(vn.dot(bt)));
				c2.set(i * 4 + 0, float(vn.dot(n)));
				c2.set(i * 4 + 1, float(vt.dot(tt)));
				c2.set(i * 4 + 2, float(vt.dot(bt)));
				c2.set(i * 4 + 3, float(vt.dot(n)));
				out_v.set(i, p);
				out_n.set(i, vn);
				if (out_t.size()) {
					out_t.set(i * 4 + 0, vt.x);
					out_t.set(i * 4 + 1, vt.y);
					out_t.set(i * 4 + 2, vt.z);
					out_t.set(i * 4 + 3, ft[i * 4 + 3]);
				}
			}
			Array ra;
			ra.resize(Mesh::ARRAY_MAX);
			ra[Mesh::ARRAY_VERTEX] = out_v;
			ra[Mesh::ARRAY_NORMAL] = out_n;
			if (out_t.size()) {
				ra[Mesh::ARRAY_TANGENT] = out_t;
			}
			ra[Mesh::ARRAY_TEX_UV] = arrays[Mesh::ARRAY_TEX_UV];
			ra[Mesh::ARRAY_TEX_UV2] = arrays[Mesh::ARRAY_TEX_UV2];
			ra[Mesh::ARRAY_COLOR] = arrays[Mesh::ARRAY_COLOR];
			ra[Mesh::ARRAY_INDEX] = arrays[Mesh::ARRAY_INDEX];
			ra[Mesh::ARRAY_CUSTOM0] = c0;
			ra[Mesh::ARRAY_CUSTOM1] = c1;
			ra[Mesh::ARRAY_CUSTOM2] = c2;
			const uint64_t fmt = ((uint64_t)Mesh::ARRAY_CUSTOM_RGBA_FLOAT << Mesh::ARRAY_FORMAT_CUSTOM0_SHIFT) |
					((uint64_t)Mesh::ARRAY_CUSTOM_RGBA_FLOAT << Mesh::ARRAY_FORMAT_CUSTOM1_SHIFT) |
					((uint64_t)Mesh::ARRAY_CUSTOM_RGBA_FLOAT << Mesh::ARRAY_FORMAT_CUSTOM2_SHIFT);
			out_mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, ra, Array(), Dictionary(), fmt);
			// Its look: the built-in cloth look from the follower's own material (as the render copy's).
			Ref<ShaderMaterial> m;
			m.instantiate();
			m->set_shader(follower_shader);
			Ref<BaseMaterial3D> sm = src->get_active_material(si);
			if (sm.is_valid()) {
				m->set_shader_parameter("albedo_texture", sm->get_texture(BaseMaterial3D::TEXTURE_ALBEDO));
				m->set_shader_parameter("albedo_color", sm->get_albedo());
				m->set_shader_parameter("roughness", sm->get_roughness());
			}
			m->set_shader_parameter("cloth_positions", pos_texture);
			m->set_shader_parameter("cloth_normals", nrm_texture);
			m->set_shader_parameter("texture_width", solver ? solver->get_texture_width() : 1);
			m->set_shader_parameter("normal_sign", normal_sign);
			m->set_shader_parameter("cloth_wetness", MAX(wet.wetness, 0.0f));
			f.materials.push_back(m);
		}
		if (out_mesh->get_surface_count() == 0) {
			continue;
		}
		MeshInstance3D *mi = memnew(MeshInstance3D);
		mi->set_mesh(out_mesh);
		for (int k = 0; k < f.materials.size(); k++) {
			mi->set_surface_override_material(k, f.materials[k]);
		}
		mi->set_cast_shadows_setting(src->get_cast_shadows_setting());
		// Beside the render copy, in the source's space (where the particles are).
		p_source->get_parent()->add_child(mi, false, INTERNAL_MODE_BACK);
		mi->set_transform(p_source->get_transform());
		mi->set_custom_aabb(render_instance ? render_instance->get_custom_aabb() : p_source->get_aabb());
		f.instance_id = mi->get_instance_id();
		f.source_id = src->get_instance_id();
		f.was_visible = src->is_visible();
		src->set_visible(false);
		follower_copies.push_back(f);
	}
}

void PhysXSkinnedCloth3D::set_simulating(bool p_simulating) {
	simulating = p_simulating;
}

PhysXSkinnedCloth3D::PhysXSkinnedCloth3D() {
	set_process_priority(100); // after AnimationPlayer has posed the skeleton
}

PhysXSkinnedCloth3D::~PhysXSkinnedCloth3D() {
	if (solver != nullptr) {
		memdelete(solver);
		solver = nullptr;
	}
}
