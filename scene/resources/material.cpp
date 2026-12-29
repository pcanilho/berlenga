/**************************************************************************/
/*  material.cpp                                                          */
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

#include "material.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "modules/modules_enabled.gen.h"
#include "core/error/error_macros.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "core/version.h"
#include "scene/main/scene_tree.h"
#include "scene/resources/shader_replacement.h"
#include "scene/resources/texture.h"
#include "servers/rendering/rain_ripples_glsl.gen.h"
#include "servers/rendering/rendering_rt_material_state.h"
#include "servers/rendering/rendering_server.h"

void Material::set_next_pass(const Ref<Material> &p_pass) {
	for (Ref<Material> pass_child = p_pass; pass_child.is_valid(); pass_child = pass_child->get_next_pass()) {
		ERR_FAIL_COND_MSG(pass_child == this, "Can't set as next_pass one of its parents to prevent crashes due to recursive loop.");
	}

	if (next_pass == p_pass) {
		return;
	}

	next_pass = p_pass;

	if (material.is_valid()) {
		RID next_pass_rid;
		if (next_pass.is_valid()) {
			next_pass_rid = next_pass->get_rid();
		}

		RS::get_singleton()->material_set_next_pass(material, next_pass_rid);
	}
}

Ref<Material> Material::get_next_pass() const {
	return next_pass;
}

void Material::set_render_priority(int p_priority) {
	ERR_FAIL_COND(p_priority < RENDER_PRIORITY_MIN);
	ERR_FAIL_COND(p_priority > RENDER_PRIORITY_MAX);

	render_priority = p_priority;

	if (material.is_valid()) {
		RS::get_singleton()->material_set_render_priority(material, p_priority);
	}
}

int Material::get_render_priority() const {
	return render_priority;
}

RID Material::get_rid() const {
	return material;
}

void Material::_validate_property(PropertyInfo &p_property) const {
	if (!_can_do_next_pass() && p_property.name == "next_pass") {
		p_property.usage = PROPERTY_USAGE_NONE;
	} else if (!_can_use_render_priority() && p_property.name == "render_priority") {
		p_property.usage = PROPERTY_USAGE_NONE;
	}
}

void Material::_mark_ready() {
	init_state = INIT_STATE_READY;
}

void Material::_mark_initialized(const Callable &p_add_to_dirty_list, const Callable &p_update_shader) {
	// If this is happening as part of resource loading, it is not safe to queue the update
	// as an addition to the dirty list. It would be if the load is happening on the main thread,
	// but even so we'd rather perform the update directly instead of using the dirty list.
	if (ResourceLoader::is_within_load()) {
		DEV_ASSERT(init_state != INIT_STATE_READY);
		if (init_state == INIT_STATE_UNINITIALIZED) { // Prevent queueing twice.
			if (p_update_shader.is_valid()) {
				init_state = INIT_STATE_INITIALIZING;
				callable_mp(this, &Material::_mark_ready).call_deferred();
				p_update_shader.call_deferred();
			} else {
				init_state = INIT_STATE_READY;
			}
		}
	} else {
		// Straightforward conditions.
		init_state = INIT_STATE_READY;
		p_add_to_dirty_list.call();
	}
}

void Material::inspect_native_shader_code() {
	SceneTree *st = Object::cast_to<SceneTree>(OS::get_singleton()->get_main_loop());
	RID shader = get_shader_rid();
	if (st && shader.is_valid()) {
		st->call_group_flags(SceneTree::GROUP_CALL_DEFERRED, "_native_shader_source_visualizer", "_inspect_shader", shader);
	}
}

RID Material::get_shader_rid() const {
	RID ret;
	GDVIRTUAL_CALL(_get_shader_rid, ret);
	return ret;
}
Shader::Mode Material::get_shader_mode() const {
	Shader::Mode ret = Shader::MODE_MAX;
	GDVIRTUAL_CALL(_get_shader_mode, ret);
	return ret;
}

bool Material::_can_do_next_pass() const {
	bool ret = false;
	GDVIRTUAL_CALL(_can_do_next_pass, ret);
	return ret;
}

bool Material::_can_use_render_priority() const {
	bool ret = false;
	GDVIRTUAL_CALL(_can_use_render_priority, ret);
	return ret;
}

Ref<Resource> Material::create_placeholder() const {
	Ref<PlaceholderMaterial> placeholder;
	placeholder.instantiate();
	return placeholder;
}

void Material::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_next_pass", "next_pass"), &Material::set_next_pass);
	ClassDB::bind_method(D_METHOD("get_next_pass"), &Material::get_next_pass);

	ClassDB::bind_method(D_METHOD("set_render_priority", "priority"), &Material::set_render_priority);
	ClassDB::bind_method(D_METHOD("get_render_priority"), &Material::get_render_priority);

	ClassDB::bind_method(D_METHOD("inspect_native_shader_code"), &Material::inspect_native_shader_code);
	ClassDB::set_method_flags(get_class_static(), StringName("inspect_native_shader_code"), METHOD_FLAGS_DEFAULT | METHOD_FLAG_EDITOR);

	ClassDB::bind_method(D_METHOD("create_placeholder"), &Material::create_placeholder);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "render_priority", PROPERTY_HINT_RANGE, itos(RENDER_PRIORITY_MIN) + "," + itos(RENDER_PRIORITY_MAX) + ",1"), "set_render_priority", "get_render_priority");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "next_pass", PROPERTY_HINT_RESOURCE_TYPE, Material::get_class_static()), "set_next_pass", "get_next_pass");

	BIND_CONSTANT(RENDER_PRIORITY_MAX);
	BIND_CONSTANT(RENDER_PRIORITY_MIN);

	GDVIRTUAL_BIND(_get_shader_rid)
	GDVIRTUAL_BIND(_get_shader_mode)
	GDVIRTUAL_BIND(_can_do_next_pass)
	GDVIRTUAL_BIND(_can_use_render_priority)
}

Material::Material() {
	render_priority = 0;
}

Material::~Material() {
	if (material.is_valid()) {
		ERR_FAIL_NULL(RenderingServer::get_singleton());
		RenderingServer::get_singleton()->free_rid(material);
	}
}

///////////////////////////////////

bool ShaderMaterial::_set(const StringName &p_name, const Variant &p_value) {
	if (shader.is_valid()) {
		const StringName *sn = remap_cache.getptr(p_name);
		if (sn) {
			set_shader_parameter(*sn, p_value);
			return true;
		}
		String s = p_name;
		if (s.begins_with("shader_parameter/")) {
			String param = s.replace_first("shader_parameter/", "");
			remap_cache[s] = param;
			set_shader_parameter(param, p_value);
			return true;
		}
#ifndef DISABLE_DEPRECATED
		// Compatibility remaps are only needed here.
		if (s.begins_with("param/")) {
			s = s.replace_first("param/", "shader_parameter/");
		} else if (s.begins_with("shader_param/")) {
			s = s.replace_first("shader_param/", "shader_parameter/");
		} else if (s.begins_with("shader_uniform/")) {
			s = s.replace_first("shader_uniform/", "shader_parameter/");
		} else {
			return false; // Not a shader parameter.
		}

		WARN_PRINT("This material (containing shader with path: '" + shader->get_path() + "') uses an old deprecated parameter names. Consider re-saving this resource (or scene which contains it) in order for it to continue working in future versions.");
		String param = s.replace_first("shader_parameter/", "");
		remap_cache[s] = param;
		set_shader_parameter(param, p_value);
		return true;
#endif
	}

	return false;
}

bool ShaderMaterial::_get(const StringName &p_name, Variant &r_ret) const {
	if (shader.is_valid()) {
		const StringName *sn = remap_cache.getptr(p_name);
		if (sn) {
			// Only return a parameter if it was previously set.
			r_ret = get_shader_parameter(*sn);
			return true;
		}
	}

	return false;
}

void ShaderMaterial::_get_property_list(List<PropertyInfo> *p_list) const {
	if (shader.is_valid()) {
		List<PropertyInfo> list;
		shader->get_shader_uniform_list(&list, true);

		HashMap<String, List<PropertyInfo>> groups;
		LocalVector<String> vgroups;

		String last_group = "<None>";

		bool is_none_group_undefined = true;
		bool is_none_group = true;

		for (const PropertyInfo &pi : list) {
			if (pi.usage == PROPERTY_USAGE_GROUP) {
				if (!pi.name.is_empty()) {
					last_group = pi.name;
					is_none_group = false;

					if (!groups.has(last_group)) {
						PropertyInfo info;
						info.usage = PROPERTY_USAGE_GROUP;
						info.name = last_group.capitalize();
						info.hint_string = "shader_parameter/";

						List<PropertyInfo> props;
						props.push_back(info);

						groups.insert(last_group, props);
						vgroups.push_back(last_group);
					}
				} else {
					last_group = "<None>";
					is_none_group = true;
				}
				continue; // Pass group.
			}

			if (is_none_group_undefined && is_none_group) {
				is_none_group_undefined = false;

				PropertyInfo info;
				info.usage = PROPERTY_USAGE_GROUP;
				info.name = "Shader Parameters";
				info.hint_string = "shader_parameter/";

				List<PropertyInfo> props;
				props.push_back(info);

				groups.insert("<None>", props);
				vgroups.push_back("<None>");
			}

			const bool is_uniform_cached = param_cache.has(pi.name);
			bool is_uniform_type_compatible = true;

			if (is_uniform_cached) {
				// Check if the uniform Variant type changed, for example vec3 to vec4.
				const Variant &cached = param_cache.get(pi.name);

				if (cached.is_array()) {
					// Allow some array conversions for backwards compatibility.
					is_uniform_type_compatible = Variant::can_convert(pi.type, cached.get_type());
				} else {
					is_uniform_type_compatible = pi.type == cached.get_type();
				}

#ifndef DISABLE_DEPRECATED
				// PackedFloat32Array -> PackedVector4Array conversion.
				if (!is_uniform_type_compatible && pi.type == Variant::PACKED_VECTOR4_ARRAY && cached.get_type() == Variant::PACKED_FLOAT32_ARRAY) {
					PackedVector4Array varray;
					PackedFloat32Array array = (PackedFloat32Array)cached;

					for (int i = 0; i + 3 < array.size(); i += 4) {
						varray.push_back(Vector4(array[i], array[i + 1], array[i + 2], array[i + 3]));
					}

					param_cache.insert(pi.name, varray);
					is_uniform_type_compatible = true;
				}
#endif

				if (is_uniform_type_compatible && pi.type == Variant::OBJECT && cached.get_type() == Variant::OBJECT) {
					// Check if the Object class (hint string) changed, for example Texture2D sampler to Texture3D.
					// Allow inheritance, Texture2D type sampler should also accept CompressedTexture2D.
					Object *cached_obj = cached;
					if (!cached_obj->is_class(pi.hint_string)) {
						is_uniform_type_compatible = false;
					}
				}
			}

			PropertyInfo info = pi;
			info.name = "shader_parameter/" + info.name;
			if (!is_uniform_cached || !is_uniform_type_compatible) {
				// Property has never been edited or its type changed, retrieve with default value.
				Variant default_value = RenderingServer::get_singleton()->shader_get_parameter_default(shader->get_rid(), pi.name);
				param_cache.insert(pi.name, default_value);
				remap_cache.insert(info.name, pi.name);
			}
			groups[last_group].push_back(info);
		}

		for (const String &group : vgroups) {
			List<PropertyInfo> &prop_infos = groups[group];
			for (const PropertyInfo &item : prop_infos) {
				p_list->push_back(item);
			}
		}
	}
}

bool ShaderMaterial::_property_can_revert(const StringName &p_name) const {
	if (shader.is_valid()) {
		if (remap_cache.has(p_name)) {
			return true;
		}
		const String sname = p_name;
		return sname == "render_priority" || sname == "next_pass";
	}
	return false;
}

bool ShaderMaterial::_property_get_revert(const StringName &p_name, Variant &r_property) const {
	if (shader.is_valid()) {
		const StringName *pr = remap_cache.getptr(p_name);
		if (pr) {
			r_property = RenderingServer::get_singleton()->shader_get_parameter_default(shader->get_rid(), *pr);
			return true;
		} else if (p_name == "render_priority") {
			r_property = 0;
			return true;
		} else if (p_name == "next_pass") {
			r_property = Variant();
			return true;
		}
	}
	return false;
}

void ShaderMaterial::set_shader_when_ready(const Ref<Shader> &p_shader) {
	if (shader_replacement.is_valid() && shader_replacement->is_pending() && shader_replacement->get_shader(0) == p_shader) {
		return;
	}
	if (p_shader.is_null() || p_shader == shader || shader.is_null() || _get_material().is_null() || !ShaderReplacement::is_wanted()) {
		set_shader(p_shader);
		return;
	}
	if (shader_replacement.is_valid()) {
		shader_replacement->cancel();
	}
	shader_replacement.instantiate();
	shader_replacement->add(p_shader, shader->get_rid());
	shader_replacement->start(callable_mp(this, &ShaderMaterial::_shader_replacement_ready));
}

void ShaderMaterial::_shader_replacement_ready() {
	set_shader(Ref<Shader>(shader_replacement->get_shader(0)));
}

void ShaderMaterial::set_shader(const Ref<Shader> &p_shader) {
	if (shader_replacement.is_valid()) {
		shader_replacement->cancel();
		shader_replacement.unref();
	}

	// Only connect/disconnect the signal when running in the editor.
	// This can be a slow operation, and `notify_property_list_changed()` (which is called by `_shader_changed()`)
	// does nothing in non-editor builds anyway. See GH-34741 for details.
	if (shader.is_valid() && Engine::get_singleton()->is_editor_hint()) {
		shader->disconnect_changed(callable_mp(this, &ShaderMaterial::_shader_changed));
	}

	shader = p_shader;

	RID rid;
	if (shader.is_valid()) {
		rid = shader->get_rid();

		if (Engine::get_singleton()->is_editor_hint()) {
			shader->connect_changed(callable_mp(this, &ShaderMaterial::_shader_changed));
		}
	}

	RID material_rid = _get_material();
	if (material_rid.is_valid()) {
		RS::get_singleton()->material_set_shader(material_rid, rid);
	}

	notify_property_list_changed(); //properties for shader exposed
	emit_changed();
}

Ref<Shader> ShaderMaterial::get_shader() const {
	return shader;
}

void ShaderMaterial::set_shader_parameter(const StringName &p_param, const Variant &p_value) {
	RID material_rid = _get_material();
	if (p_value.get_type() == Variant::NIL) {
		param_cache.erase(p_param);
		if (material_rid.is_valid()) {
			RS::get_singleton()->material_set_param(material_rid, p_param, Variant());
		}
	} else {
		Variant *v = param_cache.getptr(p_param);
		if (!v) {
			// Never assigned, also update the remap cache.
			remap_cache["shader_parameter/" + p_param.string()] = p_param;
			param_cache.insert(p_param, p_value);
		} else {
			*v = p_value;
		}

		if (p_value.get_type() == Variant::OBJECT) {
			RID tex_rid = p_value;
			if (tex_rid == RID()) {
				param_cache.erase(p_param);

				if (material_rid.is_valid()) {
					RS::get_singleton()->material_set_param(material_rid, p_param, Variant());
				}
			} else if (material_rid.is_valid()) {
				RS::get_singleton()->material_set_param(material_rid, p_param, tex_rid);
			}
		} else if (material_rid.is_valid()) {
			RS::get_singleton()->material_set_param(material_rid, p_param, p_value);
		}
	}
	_shader_parameter_set(p_param, p_value);
}

Variant ShaderMaterial::get_shader_parameter(const StringName &p_param) const {
	if (param_cache.has(p_param)) {
		return param_cache[p_param];
	} else {
		return Variant();
	}
}

void ShaderMaterial::_shader_changed() {
	notify_property_list_changed(); //update all properties
}

void ShaderMaterial::_check_material_rid() const {
	MutexLock lock(material_rid_mutex);
	if (_get_material().is_null()) {
		RID shader_rid = shader.is_valid() ? shader->get_rid() : RID();
		RID next_pass_rid;
		if (get_next_pass().is_valid()) {
			next_pass_rid = get_next_pass()->get_rid();
		}

		_set_material(RS::get_singleton()->material_create_from_shader(next_pass_rid, get_render_priority(), shader_rid));

		for (KeyValue<StringName, Variant> param : param_cache) {
			if (param.value.get_type() == Variant::OBJECT) {
				RID tex_rid = param.value;
				if (tex_rid.is_valid()) {
					RS::get_singleton()->material_set_param(_get_material(), param.key, tex_rid);
				} else {
					RS::get_singleton()->material_set_param(_get_material(), param.key, Variant());
				}
			} else {
				RS::get_singleton()->material_set_param(_get_material(), param.key, param.value);
			}
		}
	}
}

void ShaderMaterial::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_shader", "shader"), &ShaderMaterial::set_shader);
	ClassDB::bind_method(D_METHOD("set_shader_when_ready", "shader"), &ShaderMaterial::set_shader_when_ready);
	ClassDB::bind_method(D_METHOD("get_shader"), &ShaderMaterial::get_shader);
	ClassDB::bind_method(D_METHOD("set_shader_parameter", "param", "value"), &ShaderMaterial::set_shader_parameter);
	ClassDB::bind_method(D_METHOD("get_shader_parameter", "param"), &ShaderMaterial::get_shader_parameter);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "shader", PROPERTY_HINT_RESOURCE_TYPE, Shader::get_class_static()), "set_shader", "get_shader");
}

#ifdef TOOLS_ENABLED
void ShaderMaterial::get_argument_options(const StringName &p_function, int p_idx, List<String> *r_options) const {
	const String pf = p_function;
	if (p_idx == 0 && (pf == "get_shader_parameter" || pf == "set_shader_parameter")) {
		if (shader.is_valid()) {
			List<PropertyInfo> pl;
			shader->get_shader_uniform_list(&pl);
			for (const PropertyInfo &E : pl) {
				r_options->push_back(E.name.replace_first("shader_parameter/", "").quote());
			}
		}
	}
	Material::get_argument_options(p_function, p_idx, r_options);
}
#endif

bool ShaderMaterial::_can_do_next_pass() const {
	return shader.is_valid() && shader->get_mode() == Shader::MODE_SPATIAL;
}

bool ShaderMaterial::_can_use_render_priority() const {
	return shader.is_valid() && shader->get_mode() == Shader::MODE_SPATIAL;
}

Shader::Mode ShaderMaterial::get_shader_mode() const {
	if (shader.is_valid()) {
		return shader->get_mode();
	} else {
		return Shader::MODE_SPATIAL;
	}
}

RID ShaderMaterial::get_rid() const {
	_check_material_rid();
	return Material::get_rid();
}

RID ShaderMaterial::get_shader_rid() const {
	if (shader.is_valid()) {
		return shader->get_rid();
	} else {
		return RID();
	}
}

ShaderMaterial::ShaderMaterial() {
	// Material RID will be empty until it is required.
}

ShaderMaterial::~ShaderMaterial() {
}

/////////////////////////////////

HashMap<BaseMaterial3D::MaterialKey, BaseMaterial3D::ShaderData, BaseMaterial3D::MaterialKey> BaseMaterial3D::shader_map;
Mutex BaseMaterial3D::shader_map_mutex;
BaseMaterial3D::ShaderNames *BaseMaterial3D::shader_names = nullptr;
Mutex BaseMaterial3D::material_mutex;
SelfList<BaseMaterial3D>::List BaseMaterial3D::dirty_materials;

void BaseMaterial3D::init_shaders() {
	shader_names = memnew(ShaderNames);

	shader_names->albedo = "albedo";
	shader_names->specular = "specular";
	shader_names->roughness = "roughness";
	shader_names->metallic = "metallic";
	shader_names->emission = "emission";
	shader_names->emission_energy = "emission_energy";
	shader_names->emission_indirect_energy = "emission_indirect_energy";
	shader_names->normal_scale = "normal_scale";
	shader_names->rim = "rim";
	shader_names->rim_tint = "rim_tint";
	shader_names->clearcoat = "clearcoat";
	shader_names->clearcoat_roughness = "clearcoat_roughness";
	shader_names->anisotropy = "anisotropy_ratio";
	shader_names->heightmap_scale = "heightmap_scale";
	shader_names->subsurface_scattering_strength = "subsurface_scattering_strength";
	shader_names->backlight = "backlight";
	shader_names->refraction = "refraction";
	shader_names->transmission = "transmission";
	shader_names->transmission_ior = "transmission_ior";
	shader_names->transmission_attenuation_color = "transmission_attenuation_color";
	shader_names->transmission_attenuation_distance = "transmission_attenuation_distance";
	shader_names->transmission_thickness = "transmission_thickness";
	shader_names->transmission_scatter_strength = "transmission_scatter_strength";
	shader_names->transmission_scatter_color = "transmission_scatter_color";
	shader_names->transmission_scatter_anisotropy = "transmission_scatter_anisotropy";
	shader_names->hair_melanin = "hair_melanin";
	shader_names->hair_melanin_redness = "hair_melanin_redness";
	shader_names->hair_roughness = "hair_roughness";
	shader_names->hair_radial_roughness = "hair_radial_roughness";
	shader_names->hair_cuticle_tilt = "hair_cuticle_tilt";
	shader_names->hair_crown = "hair_crown";
	shader_names->hair_mask_texture_channel = "hair_mask_texture_channel";
	shader_names->wetness_porosity = "wetness_porosity";
	shader_names->wetness_standing_relief = "wetness_standing_relief";
	shader_names->wetness_amount = "wetness_amount";
	shader_names->snow_amount = "snow_amount";
	shader_names->snow_max_slope = "snow_max_slope";

	// Wetness reads WeatherMap3D's globals. A shader that names a global uniform only compiles
	// once the global exists, so they are declared here with no data (rect width 0 = no
	// weather, nothing wet); WeatherMap3D fills them. A project's own declaration wins.
	{
		Dictionary state_map;
		state_map["type"] = "sampler2D";
		state_map["value"] = "";
		GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, "shader_globals/weather_state_map", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), state_map);
		Dictionary map_rect;
		map_rect["type"] = "vec4";
		map_rect["value"] = Vector4();
		GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, "shader_globals/weather_map_rect", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), map_rect);
		{
			// Whether anything lies on each of these maps (EmptyEffectMaps): true until a map's node says otherwise.
			Dictionary lies;
			lies["type"] = "bool";
			lies["value"] = true;
			for (const char *g : { "weather_wet_lies", "weather_frost_lies", "weather_rain_lies", "weather_contact_lies", "weather_spray_lies", "plant_mud_lies", "snow_near_lies", "snow_world_lies" }) {
				GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, String("shader_globals/") + g, PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), lies);
			}
		}
		// Its contact wetness (wet where water has been): a fine square round the camera.
		GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, "shader_globals/weather_contact_map", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), state_map);
		GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, "shader_globals/weather_contact_rect", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), map_rect);
		// Its rain readers' map and the precipitation's phase (get_rain_functions_code()).
		GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, "shader_globals/weather_rain_map", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), state_map);
		GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, "shader_globals/weather_rain_rect", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), map_rect);
		GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, "shader_globals/weather_precip_phase", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), map_rect);
		// Its warm layer aloft (freezing rain): the nose's peak (C) and base (m above the ground).
		GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, "shader_globals/weather_warm_nose", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), map_rect);
		// The camera cut-out round the player (get_camera_cutout_functions_code()): target and radius 0 = none.
		GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, "shader_globals/camera_cutout", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), map_rect);
		{
			Dictionary cut_floor;
			cut_floor["type"] = "float";
			cut_floor["value"] = 0.0;
			GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, "shader_globals/camera_cutout_floor", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), cut_floor);
			// The sea's tide now (PhysXWaterSurface3D.get_tide_height(), m over its mean level): what follows the live
			// sea level and not the generator's mean one (TerrainMaterial3D's soaked beach band).
			GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, "shader_globals/sea_tide", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), cut_floor);
		}
		// The sunlight water mirrors onto what stands by it (get_water_light_shader_code(); PhysXWaterSurface3D's
		// reflected_light_enabled): no light until a water sends some.
		GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, "shader_globals/water_light_map", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), state_map);
		for (const char *g : { "water_light_ray", "water_light_sun_light", "water_light_bounds", "water_light_crest" }) {
			GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, String("shader_globals/") + g, PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), map_rect);
		}
		// Its 10 m wind (get_surface_rain_functions_code(); the weather module declares it too).
		GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, "shader_globals/weather_wind_map", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), state_map);
		// Footsteps and splashes in the ground's standing water (GroundSurface3D): a row of impacts (x, z, age,
		// amplitude) and their count in x of the info.
		GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, "shader_globals/water_impacts", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), state_map);
		GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, "shader_globals/water_impact_info", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), map_rect);
		// The rain RainFall3D falls with no weather map (x: mm/h liquid), for the rain readers then.
		GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, "shader_globals/weather_rain_fallback", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), map_rect);
		// Its hoarfrost (R, mm of water) and the surface's cooling below the air (G, K), over weather_map_rect.
		GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, "shader_globals/weather_frost_map", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), state_map);
		// Its sea spray square (R: the spray's wetness, G: salt on surfaces as 1 - exp(-g/m2 / 10)).
		GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, "shader_globals/weather_spray_map", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), state_map);
		GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, "shader_globals/weather_spray_rect", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), map_rect);
		// Snow reads SnowCover3D's globals the same way (rect width 0 = no snowpack, no snow).
		GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, "shader_globals/snow_map", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), state_map);
		GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, "shader_globals/snow_map_rect", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), map_rect);
		// Its catch map (same rect): the height the pack lies at, the canopy's load share and closure.
		GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, "shader_globals/snow_catch_map", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), state_map);
		// And its world tier, the coarse pack over the whole terrain drawn outside the near square.
		GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, "shader_globals/snow_world_map", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), state_map);
		GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, "shader_globals/snow_world_rect", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), map_rect);
		// Under the path tracer every ice grain a facet, per ray (docs/ideas/snow.md, follow-up 5). On by
		// default (it settles with the denoiser or many samples); off, the path tracer uses the raster's
		// footprint grid.
		Dictionary exact;
		exact["type"] = "bool";
		exact["value"] = true;
		GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, "shader_globals/snow_exact_glints", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), exact);
		// The snowpack's grain scan (TerrainMaterial3D's snow_scan publishes it): normal, roughness and
		// (1 / tile, normal strength, roughness mean, on); w 0 = none, the snow keeps its own smooth surface.
		GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, "shader_globals/snow_grain_normal", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), state_map);
		GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, "shader_globals/snow_grain_roughness", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), state_map);
		GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, "shader_globals/snow_grain_params", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), map_rect);
		// The mud scan (TerrainMaterial3D's mud_scan slot publishes it) for the plain-material ground patch: albedo,
		// normal, roughness, height and (1 / tile, normal strength, 0, on); w 0 = none.
		GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, "shader_globals/ground_mud_albedo", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), state_map);
		GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, "shader_globals/ground_mud_normal", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), state_map);
		GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, "shader_globals/ground_mud_roughness", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), state_map);
		GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, "shader_globals/ground_mud_height", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), state_map);
		GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, "shader_globals/ground_mud_params", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), map_rect);
		// The sand scans (TerrainMaterial3D's sand layer and beach overlay publish them) for the plain-material ground
		// patch's sand: albedo, normal, roughness and (1 / tile, normal strength, roughness mean, on) each; the beach band
		// (sea level, beach height, 0, on): the terrain's own beach mask.
		for (const char *g : { "ground_sand_scan_albedo", "ground_sand_scan_normal", "ground_sand_scan_roughness", "ground_sand_scan_height", "ground_beach_scan_albedo", "ground_beach_scan_normal", "ground_beach_scan_roughness", "ground_beach_scan_height" }) {
			GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, String("shader_globals/") + g, PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), state_map);
		}
		for (const char *g : { "ground_sand_scan_params", "ground_beach_scan_params", "ground_beach_band" }) {
			GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, String("shader_globals/") + g, PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), map_rect);
		}
		// Ground deformation reads GroundSurface3D's (rect width 0 = none: nothing lowered, nothing moved).
		GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, "shader_globals/ground_deform_map", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), state_map);
		GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, "shader_globals/ground_deform_rect", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), map_rect);
		GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, "shader_globals/ground_deform_height", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), state_map);
		GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, "shader_globals/ground_deform_height_rect", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), map_rect);
		GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, "shader_globals/ground_deform_skirt", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), map_rect);
		// Its finer near field (docs/ideas/mud.md, stage 0), used inside its own square.
		GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, "shader_globals/ground_deform_near_map", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), state_map);
		GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, "shader_globals/ground_deform_near_rect", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), map_rect);
		// The clods stuck to vehicles' bodies (docs/ideas/mud.md, stage 4b): a row per PhysXVehicle3D.
		GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, "shader_globals/vehicle_mud_splats", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), state_map);
		// And its wind ripples (docs/ideas/sand.md, stage 3): a fine height layer over the middle of the patch.
		GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, "shader_globals/ground_ripple_map", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), state_map);
		GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, "shader_globals/ground_ripple_rect", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), map_rect);
		// The grown ripple field's slope (periodic, mipmapped) for the far ripples past the window.
		GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, "shader_globals/ground_ripple_far", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), state_map);
		// And its pore water (sand stage 4): wetness and sheen on the lattice, the last row its rect.
		GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, "shader_globals/ground_wet_map", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), state_map);
		// And its worn-in tracks (docs/ideas/mud.md, round 14.2): wheel passes on the lattice (rect w 1 when set).
		GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, "shader_globals/ground_wear_map", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), state_map);
		GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, "shader_globals/ground_wear_rect", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), map_rect);
	}
	shader_names->point_size = "point_size";
	shader_names->uv1_scale = "uv1_scale";
	shader_names->uv1_offset = "uv1_offset";
	shader_names->uv2_scale = "uv2_scale";
	shader_names->uv2_offset = "uv2_offset";
	shader_names->uv1_blend_sharpness = "uv1_blend_sharpness";
	shader_names->uv2_blend_sharpness = "uv2_blend_sharpness";

	shader_names->particles_anim_h_frames = "particles_anim_h_frames";
	shader_names->particles_anim_v_frames = "particles_anim_v_frames";
	shader_names->particles_anim_loop = "particles_anim_loop";
	shader_names->heightmap_min_layers = "heightmap_min_layers";
	shader_names->heightmap_max_layers = "heightmap_max_layers";
	shader_names->heightmap_flip = "heightmap_flip";

	shader_names->grow = "grow";

	shader_names->ao_light_affect = "ao_light_affect";

	shader_names->proximity_fade_distance = "proximity_fade_distance";
	shader_names->distance_fade_min = "distance_fade_min";
	shader_names->distance_fade_max = "distance_fade_max";

	shader_names->msdf_pixel_range = "msdf_pixel_range";
	shader_names->msdf_outline_size = "msdf_outline_size";

	shader_names->metallic_texture_channel = "metallic_texture_channel";
	shader_names->ao_texture_channel = "ao_texture_channel";
	shader_names->clearcoat_texture_channel = "clearcoat_texture_channel";
	shader_names->rim_texture_channel = "rim_texture_channel";
	shader_names->heightmap_texture_channel = "heightmap_texture_channel";
	shader_names->refraction_texture_channel = "refraction_texture_channel";

	shader_names->transmittance_color = "transmittance_color";
	shader_names->transmittance_depth = "transmittance_depth";
	shader_names->transmittance_boost = "transmittance_boost";

	shader_names->texture_names[TEXTURE_ALBEDO] = "texture_albedo";
	shader_names->texture_names[TEXTURE_METALLIC] = "texture_metallic";
	shader_names->texture_names[TEXTURE_ROUGHNESS] = "texture_roughness";
	shader_names->texture_names[TEXTURE_EMISSION] = "texture_emission";
	shader_names->texture_names[TEXTURE_NORMAL] = "texture_normal";
	shader_names->texture_names[TEXTURE_BENT_NORMAL] = "texture_bent_normal";
	shader_names->texture_names[TEXTURE_TRANSMISSION] = "texture_transmission";
	shader_names->texture_names[TEXTURE_HAIR_MASK] = "texture_hair_mask";
	shader_names->texture_names[TEXTURE_RIM] = "texture_rim";
	shader_names->texture_names[TEXTURE_CLEARCOAT] = "texture_clearcoat";
	shader_names->texture_names[TEXTURE_FLOWMAP] = "texture_flowmap";
	shader_names->texture_names[TEXTURE_AMBIENT_OCCLUSION] = "texture_ambient_occlusion";
	shader_names->texture_names[TEXTURE_HEIGHTMAP] = "texture_heightmap";
	shader_names->texture_names[TEXTURE_SUBSURFACE_SCATTERING] = "texture_subsurface_scattering";
	shader_names->texture_names[TEXTURE_SUBSURFACE_TRANSMITTANCE] = "texture_subsurface_transmittance";
	shader_names->texture_names[TEXTURE_BACKLIGHT] = "texture_backlight";
	shader_names->texture_names[TEXTURE_REFRACTION] = "texture_refraction";
	shader_names->texture_names[TEXTURE_DETAIL_MASK] = "texture_detail_mask";
	shader_names->texture_names[TEXTURE_DETAIL_ALBEDO] = "texture_detail_albedo";
	shader_names->texture_names[TEXTURE_DETAIL_NORMAL] = "texture_detail_normal";
	shader_names->texture_names[TEXTURE_ORM] = "texture_orm";

	shader_names->alpha_scissor_threshold = "alpha_scissor_threshold";
	shader_names->alpha_hash_scale = "alpha_hash_scale";

	shader_names->alpha_antialiasing_edge = "alpha_antialiasing_edge";
	shader_names->albedo_texture_size = "albedo_texture_size";
	shader_names->z_clip_scale = "z_clip_scale";
	shader_names->fov_override = "fov_override";

	shader_names->rt_base_material_state = RTBaseMaterialState::PARAM_NAME;
}

HashMap<uint64_t, Ref<StandardMaterial3D>> BaseMaterial3D::materials_for_2d;

void BaseMaterial3D::finish_shaders() {
	materials_for_2d.clear();

	dirty_materials.clear();

	memdelete(shader_names);
	shader_names = nullptr;
}

// Weather lines as shader code (docs/ideas/terrain-material.md). BaseMaterial3D writes these into its own
// shader, and get_wetness_shader_code() / get_snow_shader_code() hand the same text to any other shader
// (terrain shaders above all), so there is one source and the two never drift apart. The path tracer applies
// the same lines for BaseMaterial3D in scene_raytracing_raygen.glsl; a ShaderMaterial runs this code in its own
// hit shader.
String BaseMaterial3D::get_frost_sampling_code() {
	return R"(global uniform sampler2D weather_frost_map;
global uniform bool weather_frost_lies; // something is frosted or rimed (EmptyEffectMaps), as the other maps' own

// Hoarfrost on exposed surfaces (WeatherMap3D dew_and_frost), mm of water; 0 with no weather map.
float weather_frost_at(vec3 p_world_pos) {
	if (weather_map_rect.z <= 0.0 || !weather_frost_lies) {
		return 0.0;
	}
	vec2 half_texel = 0.5 / vec2(textureSize(weather_frost_map, 0));
	vec2 uv = clamp((p_world_pos.xz - weather_map_rect.xy) / weather_map_rect.zw, half_texel, 1.0 - half_texel);
	return max(textureLod(weather_frost_map, uv, 0.0).r, 0.0);
}

// Rime on twigs and edges (WeatherMap3D rime): mm along the horizontal way into the wind it grew from (x, z); zero
// with no weather map.
vec2 weather_rime_at(vec3 p_world_pos) {
	if (weather_map_rect.z <= 0.0 || !weather_frost_lies) {
		return vec2(0.0);
	}
	vec2 half_texel = 0.5 / vec2(textureSize(weather_frost_map, 0));
	vec2 uv = clamp((p_world_pos.xz - weather_map_rect.xy) / weather_map_rect.zw, half_texel, 1.0 - half_texel);
	return textureLod(weather_frost_map, uv, 0.0).ba;
}

global uniform sampler2D weather_spray_map;
global uniform vec4 weather_spray_rect;
global uniform bool weather_spray_lies;

// Sea salt on surfaces (WeatherMap3D sea_spray) as 1 - exp(-g/m2 / 10), 0..1; 0 outside its square, easing out over
// the square's outer twentieth.
float weather_salt_at(vec3 p_world_pos) {
	if (weather_spray_rect.z <= 0.0 || !weather_spray_lies) {
		return 0.0;
	}
	vec2 uv = (p_world_pos.xz - weather_spray_rect.xy) / weather_spray_rect.zw;
	vec2 e = min(uv, 1.0 - uv);
	float edge = smoothstep(0.0, 0.05, min(e.x, e.y));
	return edge > 0.0 ? textureLod(weather_spray_map, uv, 0.0).g * edge : 0.0;
}
)";
}

String BaseMaterial3D::get_wetness_functions_code(bool p_from_weather) {
	String code;
	if (p_from_weather) {
		code += R"(global uniform sampler2D weather_state_map;
global uniform vec4 weather_map_rect;
global uniform sampler2D weather_contact_map;
global uniform vec4 weather_contact_rect;
global uniform bool weather_wet_lies;
global uniform bool weather_contact_lies;

// Wet where water has been (WeatherMap3D contact wetness, 0..1); 0 outside its square, easing out
// over the square's outer tenth so its edge never shows.
float weather_contact_wetness_at(vec3 p_world_pos) {
	if (weather_contact_rect.z <= 0.0 || !weather_contact_lies) {
		return 0.0;
	}
	vec2 uv = (p_world_pos.xz - weather_contact_rect.xy) / weather_contact_rect.zw;
	vec2 e = min(uv, 1.0 - uv);
	float edge = smoothstep(0.0, 0.1, min(e.x, e.y));
	if (edge <= 0.0) {
		return 0.0;
	}
	// Catmull-Rom from five bilinear taps (the corner taps dropped; Jimenez 2016, Filmic SMAA): prints a texel or two
	// across keep their shape instead of a bilinear texel's square.
	vec2 ts = vec2(textureSize(weather_contact_map, 0));
	vec2 sp = uv * ts;
	vec2 t1 = floor(sp - 0.5) + 0.5;
	vec2 f = sp - t1;
	vec2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f));
	vec2 w1 = 1.0 + f * f * (-2.5 + 1.5 * f);
	vec2 w2 = f * (0.5 + f * (2.0 - 1.5 * f));
	vec2 w3 = f * f * (-0.5 + 0.5 * f);
	vec2 w12 = w1 + w2;
	vec2 t0 = (t1 - 1.0) / ts;
	vec2 t3 = (t1 + 2.0) / ts;
	vec2 t12 = (t1 + w2 / w12) / ts;
	float a = w12.x * w0.y, b = w0.x * w12.y, c = w12.x * w12.y, d = w3.x * w12.y, g = w12.x * w3.y;
	float r = textureLod(weather_contact_map, vec2(t12.x, t0.y), 0.0).r * a + textureLod(weather_contact_map, vec2(t0.x, t12.y), 0.0).r * b + textureLod(weather_contact_map, t12, 0.0).r * c + textureLod(weather_contact_map, vec2(t3.x, t12.y), 0.0).r * d + textureLod(weather_contact_map, vec2(t12.x, t3.y), 0.0).r * g;
	return clamp(r / (a + b + c + d + g), 0.0, 1.0) * edge;
}

// Ground wetness from the weather map (0 dry, 1 soaked) and where water has been; 0 with no weather map.
// p_contact_shape scales where water has been: a printed ground's own outline (ground_contact_shape()), finer than
// the contact map's texels.
float weather_wetness_at(vec3 p_world_pos, float p_contact_shape) {
	if (weather_map_rect.z <= 0.0) {
		return 0.0;
	}
	float contact = weather_contact_wetness_at(p_world_pos) * p_contact_shape;
	if (!weather_wet_lies) {
		return max(contact, 0.0);
	}
	vec2 half_texel = 0.5 / vec2(textureSize(weather_state_map, 0));
	vec2 uv = clamp((p_world_pos.xz - weather_map_rect.xy) / weather_map_rect.zw, half_texel, 1.0 - half_texel);
	return max(textureLod(weather_state_map, uv, 0.0).g, contact);
}
float weather_wetness_at(vec3 p_world_pos) {
	return weather_wetness_at(p_world_pos, 1.0);
}
)";
		code += get_frost_sampling_code();
	}
	code += R"(
// Wet surfaces. p_normal_y is the world normal's up component (undersides catch less rain).
// Wet darkening (Lekner and Dorf 1988, Appl. Opt. 27, 1278): light the wet surface scatters back meets the water's
// surface from below, and a share p of it is reflected back down to be absorbed again. For a dry albedo a, the wet one
// is a (1 - p) / (1 - p a) (their eq. 1; the film's own front reflection is the BRDF's specular). p = 0.475 for water
// (their eq. 9, isotropic light, n 1.333). Dark materials darken more in proportion: 0.6 goes to 0.44, 0.2 to 0.12.
// It matches Angstrom's (1925) measured dry and wet sand (0.182 to 0.091; this gives 0.105) and black mould (0.141
// to 0.084; 0.079). The share of the surface the water wets: porosity from 0.5 up wets through; below, a waxy or
// hydrophobic face beads instead (not measured: a mapping, docs/ideas/param-audit-valence.md).
// The path tracer and the raster share rain_wet_albedo() and rain_wet_share() (raytracing_rain_inc.glsl); the lines
// are repeated here for shaders without the rain functions. Smoothing: Lagarde 2013 ("Water drop 3b"), not measured.
vec3 weather_wet_albedo(vec3 p_albedo) {
	return p_albedo * 0.525 / (1.0 - 0.475 * p_albedo);
}
void weather_wetness_apply(float p_wet, float p_normal_y, float p_metallic, float p_porosity, inout vec3 r_albedo, inout float r_roughness) {
	float wet = clamp(p_wet, 0.0, 1.0) * smoothstep(-0.6, 0.2, p_normal_y);
	r_albedo = mix(r_albedo, weather_wet_albedo(r_albedo), wet * (1.0 - p_metallic) * smoothstep(0.0, 0.5, p_porosity));
	r_roughness *= mix(1.0, mix(1.0, 0.2, (1.0 - p_metallic) * p_porosity), 0.5 * wet);
}

// Hoarfrost: ice crystals grown from the air on the faces that see the sky (they cool by radiation), white and
// matte; a few tenths of a millimetre of water frost the surface over (fresh rime's albedo about 0.8, Warren 1982).
// Returns the cover, for what else it hides.
float weather_frost_apply(float p_frost, float p_normal_y, inout vec3 r_albedo, inout float r_roughness) {
	float cover = smoothstep(0.0, 0.3, p_frost) * smoothstep(0.0, 0.8, p_normal_y);
	r_albedo = mix(r_albedo, vec3(0.78, 0.8, 0.84), 0.65 * cover);
	r_roughness = mix(r_roughness, 0.8, cover);
	return cover;
}

// Smooth value noise for the rime's grain (trilinear over hashed lattice values, quintic fade).
float weather_rime_vn(vec3 p) {
	vec3 i = floor(p);
	vec3 f = p - i;
	f = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
	vec4 h = vec4(0.0, 57.0, 113.0, 170.0) + dot(i, vec3(1.0, 57.0, 113.0));
	vec4 a = fract(sin(h) * 43758.5453);
	vec4 b = fract(sin(h + 1.0) * 43758.5453);
	vec4 x = mix(a, b, f.x);
	vec2 y = mix(x.xz, x.yw, f.y);
	return mix(y.x, y.y, f.z);
}

// Rime (docs/ideas/world-links.md, "Rime"): supercooled cloud frozen on what stands in the wind, on the faces turned
// into it first; a thick deposit wraps round to the sides (rime ice on summit trees, "snow ghosts"). White and matte,
// soft rime's albedo about 0.8 (Warren 1982). p_rime from weather_rime_at(), p_normal the world normal, p_pos the
// world position (the feathers' grain: cells drawn out along the wind, as feathers grow, and finer crust between).
// Returns the cover.
float weather_rime_apply(vec2 p_rime, vec3 p_normal, vec3 p_pos, inout vec3 r_albedo, inout float r_roughness) {
	float mm = length(p_rime);
	if (mm <= 0.05) {
		return 0.0;
	}
	vec3 into = vec3(p_rime.x, 0.0, p_rime.y) / mm;
	// The grain in a frame with one axis along the wind: feathers some centimetres long, a few millimetres across.
	vec3 side = normalize(cross(into, vec3(0.0, 1.0, 0.0)));
	vec3 q = vec3(dot(p_pos, into) * 18.0, p_pos.y * 70.0, dot(p_pos, side) * 70.0);
	float grain = 0.6 * weather_rime_vn(q) + 0.4 * weather_rime_vn(q * 2.7 + 19.0);
	float patch = weather_rime_vn(p_pos * 2.5 + 7.0);
	float wrap = 0.5 * smoothstep(30.0, 150.0, mm);
	float face = smoothstep(0.05 - wrap, 0.55 - wrap, dot(p_normal, into) + 0.3 * (patch - 0.5));
	float cover = smoothstep(0.3, 4.0, mm) * face * smoothstep(-0.9, -0.4, p_normal.y);
	// Thin rime is separate feathers with the surface between them; thick rime is a crust.
	float fill = smoothstep(1.0 - smoothstep(0.5, 25.0, mm) - 0.15, 1.0 - smoothstep(0.5, 25.0, mm) + 0.15, grain + 0.2 * patch);
	cover *= mix(0.35, 1.0, fill);
	r_albedo = mix(r_albedo, vec3(0.84, 0.86, 0.9) * (0.9 + 0.1 * grain), 0.9 * cover);
	r_roughness = mix(r_roughness, 0.85, cover);
	return cover;
}

// Salt bloom (efflorescence) on stone (docs/ideas/world-links.md, "Salt bloom"): the spray's salt crystallises where
// the film dries, a white halite crust in the sheltered stone that keeps it (p_keep 0..1: hollows and steep faces
// high, rain-washed tops low), patchy (p_patch 0..1, noise) and grainy (p_grain), gone under any film of water (p_wet), back as it dries
// (Mustoe 1982; Goudie and Viles 1997; Huinink et al. 2004). The rocks' own shader keeps a like rule. Returns the
// crust's share.
float weather_salt_bloom_apply(float p_salt, float p_wet, float p_keep, float p_patch, float p_grain, inout vec3 r_albedo, inout float r_roughness) {
	if (p_salt <= 0.0) {
		return 0.0;
	}
	// The load sets how much of the stone the crust takes (at most 0.4 of it: a bloom is patchy, never a coat of
	// paint); the patches fill from their highest values down with soft, thin edges, so a light load shows as
	// scattered faint patches.
	float share = 0.4 * smoothstep(0.12, 0.65, p_salt * p_keep);
	float crust = smoothstep(1.0 - share - 0.07, 1.0 - share + 0.07, p_patch) * smoothstep(0.0, 0.05, share) * (1.0 - smoothstep(0.08, 0.35, p_wet));
	// The crust is a mat of crystals, thicker and thinner grain to grain (p_grain 0..1, fine noise; 0.5 unresolved).
	r_albedo = mix(r_albedo, vec3(0.82, 0.81, 0.78), crust * (0.55 + 0.45 * p_grain));
	r_roughness = mix(r_roughness, 0.92, crust);
	return crust;
}

// Salt spray burn on leaves (Boyce 1954; foliar chloride necrosis): from about 2 g/m2 of sea salt (p_salt 0.15) the
// leaves brown one by one (p_hash, 0..1 steady per leaf), each from the tip and edges in, until by about 20 g/m2
// (0.85) most are dead brown. Returns the share browned, for the light through the leaf.
float weather_salt_burn_apply(float p_salt, float p_hash, inout vec3 r_albedo) {
	float b = smoothstep(0.15, 0.85, p_salt);
	if (b <= 0.0) {
		return 0.0;
	}
	float leaf = smoothstep(p_hash - 0.1, p_hash + 0.1, b * 1.1);
	float lum = dot(r_albedo, vec3(0.2126, 0.7152, 0.0722));
	vec3 brown = vec3(0.36, 0.25, 0.11) * clamp(lum * 4.0, 0.6, 1.3);
	float burnt = clamp(0.85 * leaf + 0.15 * b, 0.0, 1.0);
	r_albedo = mix(r_albedo, brown, burnt);
	return burnt;
}
)";
	return code;
}

// Rain (docs/ideas/rain.md): the raindrop rings every water surface draws (rain_ripples(), the same file the path
// tracer includes) and, with p_from_weather, the weather's rain at a point. Any shader may add this once.
String BaseMaterial3D::get_rain_functions_code(bool p_from_weather) {
	String code = RAIN_RIPPLES_GLSL;
	if (p_from_weather) {
		code += R"(
global uniform sampler2D weather_rain_map; // precipitation mm/h, canopy wetness, canopy drip mm/h
global uniform vec4 weather_rain_rect; // x, z, size; size 0 = no weather
global uniform bool weather_rain_lies; // it rains, or canopies hold or drip water, somewhere on the map
global uniform vec4 weather_precip_phase; // ground air temperature (C), lapse (K/m), humidity, ground height (m)
global uniform vec4 weather_warm_nose; // warm layer aloft: peak (C, 0 none), base (m above the ground)
global uniform vec4 weather_rain_fallback; // with no weather map: x the rain RainFall3D falls (mm/h liquid)

vec4 weather_rain_sample(vec3 p_world_pos) {
	if (weather_rain_rect.z <= 0.0 || !weather_rain_lies) {
		return vec4(0.0);
	}
	vec2 half_texel = 0.5 / vec2(textureSize(weather_rain_map, 0));
	vec2 uv = clamp((p_world_pos.xz - weather_rain_rect.xy) / weather_rain_rect.zw, half_texel, 1.0 - half_texel);
	return textureLod(weather_rain_map, uv, 0.0);
}

// The air's temperature at a height, and the rain (mm/h, liquid) there: WeatherMap3D.get_rainfall_at().
float weather_air_temperature_at(vec3 p_world_pos) {
	return weather_precip_phase.x - weather_precip_phase.y * (p_world_pos.y - weather_precip_phase.w);
}
float weather_rainfall_at(vec3 p_world_pos) {
	if (weather_rain_rect.z <= 0.0) {
		return max(weather_rain_fallback.x, 0.0); // no weather map: the rain RainFall3D falls, already liquid
	}
	float r = weather_rain_sample(p_world_pos).r;
	return r > 0.0 ? r * rain_liquid_share_nose(weather_air_temperature_at(p_world_pos), weather_precip_phase.z, p_world_pos.y - weather_precip_phase.w, weather_warm_nose.x, weather_warm_nose.y) : 0.0;
}
// Leaves' wetness from the canopy's held water (0..1), and the drip off them (mm/h): Rutter's interception.
float weather_canopy_wetness_at(vec3 p_world_pos) {
	return weather_rain_sample(p_world_pos).g;
}
float weather_canopy_drip_at(vec3 p_world_pos) {
	return weather_rain_sample(p_world_pos).b;
}
)";
	}
	return code;
}

// Rain on a face (docs/ideas/engine-gaps-from-game.md, A): rain_surface_catch() fed from the weather (its rain and
// drip, the 10 m wind and the surface film), the inputs every rain-on-surface look reads (drops and runners on glass,
// streaks on walls, puddles' fill). The path tracer reads the same maps (scene_raytracing_raygen.glsl,
// pt_weather_surface_rain()). p_air is the surface's own motion through the air, negated (a vehicle's slipstream,
// world m/s), added to the wind. Zero with no weather map.
String BaseMaterial3D::get_surface_rain_functions_code(bool p_state_map_declared) {
	String code = R"(
global uniform sampler2D weather_wind_map; // 10 m wind (m/s, world xz), over weather_rain_rect
)";
	if (!p_state_map_declared) {
		code += "global uniform sampler2D weather_state_map; // green: the surface film (0..1), over weather_rain_rect\n";
	}
	code += R"(
vec4 weather_surface_rain(vec3 p_world_pos, vec3 p_world_normal, vec3 p_air) {
	if (weather_rain_rect.z <= 0.0) {
		return vec4(0.0);
	}
	vec2 half_texel = 0.5 / vec2(textureSize(weather_rain_map, 0));
	vec2 uv = clamp((p_world_pos.xz - weather_rain_rect.xy) / weather_rain_rect.zw, half_texel, 1.0 - half_texel);
	vec2 wind = textureLod(weather_wind_map, uv, 0.0).rg + p_air.xz;
	float film = textureLod(weather_state_map, uv, 0.0).g;
	return rain_surface_catch(p_world_normal, weather_rainfall_at(p_world_pos), weather_canopy_drip_at(p_world_pos), wind, film);
}
vec4 weather_surface_rain(vec3 p_world_pos, vec3 p_world_normal) {
	return weather_surface_rain(p_world_pos, p_world_normal, vec3(0.0));
}
// The water standing on a face (mm over its mean): rain_surface_puddle() from the weather's pooled water.
float weather_surface_puddle(vec3 p_world_pos, vec3 p_world_normal) {
	if (weather_rain_rect.z <= 0.0) {
		return 0.0;
	}
	vec2 half_texel = 0.5 / vec2(textureSize(weather_state_map, 0));
	vec2 uv = clamp((p_world_pos.xz - weather_rain_rect.xy) / weather_rain_rect.zw, half_texel, 1.0 - half_texel);
	return rain_surface_puddle(p_world_normal, textureLod(weather_state_map, uv, 0.0).b);
}
)";
	return code;
}

// Footsteps and splashes in standing water (water_impact_ripple(), docs/ideas/rain.md step 7): the impacts
// GroundSurface3D publishes, live ones first (the path tracer reads the same row).
String BaseMaterial3D::get_water_impact_functions_code() {
	return R"(
global uniform sampler2D water_impacts; // x, z, age (s), amplitude; one texel per impact
global uniform vec4 water_impact_info; // x: live impacts (the first x texels)

vec2 water_impacts_slope(vec2 p_xz, float p_footprint) {
	vec2 s = vec2(0.0);
	int n = min(int(water_impact_info.x), textureSize(water_impacts, 0).x);
	for (int i = 0; i < n; i++) {
		s += water_impact_ripple(p_xz, texelFetch(water_impacts, ivec2(i, 0), 0), p_footprint);
	}
	return s;
}
)";
}

// Glaze (docs/ideas/trees.md 5be): the clear ice freezing rain leaves over everything it wets, p_mm of radial ice
// (WeatherMap3D's rain map, alpha). Lagarde 2013's accumulated water ("Water drop 3b"), frozen: a film forms within
// the first millimetre; the surface is ice's (n 1.31, F0 0.018: specular 0.225), smooth but for frozen ripples; the
// surface under it is seen soaked (its pores hold the frozen water, as wet); a few millimetres fill its relief.
// Returns how far the relief is filled (0..1), for the normal. The path tracer has the same lines
// (scene_raytracing_raygen.glsl).
String BaseMaterial3D::get_glaze_functions_code() {
	return R"(
float weather_glaze_apply(float p_mm, float p_porosity, float p_metallic, inout vec3 r_albedo, inout float r_roughness, inout float r_specular) {
	float cover = smoothstep(0.0, 1.0, p_mm);
	if (cover <= 0.0) {
		return 0.0;
	}
	r_albedo = mix(r_albedo, r_albedo * 0.525 / (1.0 - 0.475 * r_albedo), cover * (1.0 - p_metallic) * smoothstep(0.0, 0.5, p_porosity)); // Lekner and Dorf 1988 (weather_wetness_apply())
	r_roughness = mix(r_roughness, 0.06, cover);
	r_specular = mix(r_specular, 0.225, cover);
	return cover * smoothstep(0.5, 6.0, p_mm);
}
)";
}

String BaseMaterial3D::get_snow_functions_code(bool p_from_weather) {
	String code;
	if (p_from_weather) {
		code += R"(global uniform sampler2D snow_map;
global uniform sampler2D snow_catch_map;
global uniform vec4 snow_map_rect;
global uniform sampler2D snow_world_map;
global uniform vec4 snow_world_rect;
global uniform bool snow_near_lies; // on the ground or in the crowns, anywhere in the near square; and in the world tier
global uniform bool snow_world_lies;

// A cover map read with a cubic B-spline (four bilinear taps, Sigg and Hadwiger 2005, GPU Gems 2 ch. 20), so a
// cell's edge is a smooth curve, not the corners and straight runs of the bilinear read.
vec4 snow_map_bspline(sampler2D p_map, vec2 p_uv) {
	vec2 size = vec2(textureSize(p_map, 0));
	vec2 st = p_uv * size - 0.5;
	vec2 i = floor(st);
	vec2 f = st - i;
	vec2 f2 = f * f;
	vec2 f3 = f2 * f;
	vec2 w0 = (1.0 - 3.0 * f + 3.0 * f2 - f3) / 6.0;
	vec2 w1 = (4.0 - 6.0 * f2 + 3.0 * f3) / 6.0;
	vec2 w2 = (1.0 + 3.0 * f + 3.0 * f2 - 3.0 * f3) / 6.0;
	vec2 w3 = f3 / 6.0;
	vec2 g0 = w0 + w1;
	vec2 g1 = w2 + w3;
	vec2 half_texel = 0.5 / size;
	vec2 t0 = clamp((i + 0.5 - 1.0 + w1 / g0) / size, half_texel, 1.0 - half_texel);
	vec2 t1 = clamp((i + 0.5 + 1.0 + w3 / g1) / size, half_texel, 1.0 - half_texel);
	return g0.y * (g0.x * textureLod(p_map, t0, 0.0) + g1.x * textureLod(p_map, vec2(t1.x, t0.y), 0.0)) +
			g1.y * (g0.x * textureLod(p_map, vec2(t0.x, t1.y), 0.0) + g1.x * textureLod(p_map, t1, 0.0));
}

// Value noise in 3D: the field lies in space, not on the map, so on a steep bank it is not drawn out downhill.
float snow_value_noise(vec3 p_p) {
	vec3 i = floor(p_p);
	vec3 f = fract(p_p);
	f = f * f * (3.0 - 2.0 * f);
	vec2 o = vec2(0.0, 1.0);
	float a = fract(sin(dot(i, vec3(127.1, 311.7, 74.7))) * 43758.5453);
	float b = fract(sin(dot(i + o.yxx, vec3(127.1, 311.7, 74.7))) * 43758.5453);
	float c = fract(sin(dot(i + o.xyx, vec3(127.1, 311.7, 74.7))) * 43758.5453);
	float d = fract(sin(dot(i + o.yyx, vec3(127.1, 311.7, 74.7))) * 43758.5453);
	float e = fract(sin(dot(i + o.xxy, vec3(127.1, 311.7, 74.7))) * 43758.5453);
	float g = fract(sin(dot(i + o.yxy, vec3(127.1, 311.7, 74.7))) * 43758.5453);
	float k = fract(sin(dot(i + o.xyy, vec3(127.1, 311.7, 74.7))) * 43758.5453);
	float l = fract(sin(dot(i + o.yyy, vec3(127.1, 311.7, 74.7))) * 43758.5453);
	return mix(mix(mix(a, b, f.x), mix(c, d, f.x), f.y), mix(mix(e, g, f.x), mix(k, l, f.x), f.y), f.z);
}

// The depth within a cell over the cell's mean: the map holds a cell's mean depth, and within it the depth is
// spread lognormally (coefficient of variation 0.5, open terrain in Liston 2004, "Representing subgrid snow
// cover heterogeneities in regional and global models"), laid out by a fixed field of drifts and hollows some
// metres across. So a thinning cell melts out in patches that follow that field, its covered share falling
// along the depletion curve, not all at once along the cell's edge.
float snow_subgrid(vec3 p_pos, float p_cell) {
	// Only what the map does not resolve: a grid holds wavelengths of two cells and up (Nyquist), and the
	// noise's octaves have wavelengths of about twice their lattice, so an octave counts in full when its lattice
	// is at most the cell, and not at all from two cells up. On a 1 m square the drifts and hollows are the
	// map's own (lee loading, scour, Sx); only the 1.3 m octave is left under the cell.
	float w0 = clamp(2.0 - 9.0 / p_cell, 0.0, 1.0);
	float w1 = clamp(2.0 - 3.5 / p_cell, 0.0, 1.0);
	float w2 = clamp(2.0 - 1.3 / p_cell, 0.0, 1.0);
	float n = 0.55 * w0 * (snow_value_noise(p_pos / 9.0) - 0.5) + 0.3 * w1 * (snow_value_noise(p_pos / 3.5 + 17.0) - 0.5) + 0.15 * w2 * (snow_value_noise(p_pos / 1.3 + 5.0) - 0.5);
	float z = clamp(n / 0.15, -3.0, 3.0);
	// The thinning fringe: near the melt-out line the last centimetres break up at the scale of stones and
	// tussocks under them, so the edge goes over a metre or so of speckle, not at once.
	float m = 0.6 * snow_value_noise(p_pos / 1.1 + 3.0) + 0.4 * snow_value_noise(p_pos / 0.45 + 9.0);
	float zf = clamp((m - 0.5) / 0.17, -3.0, 3.0);
	// The mean stays the cell's: the lognormal's -sigma^2/2, with the share of the spread the octaves left keep.
	float kept = length(vec3(0.55 * w0, 0.3 * w1, 0.15 * w2)) / length(vec3(0.55, 0.3, 0.15));
	return exp(0.47 * z + 0.5 * zf - 0.5 * (0.47 * kept) * (0.47 * kept) - 0.125);
}

// The cell size (m) of the snow map that answers at a world position: the near square's, faded to the world
// tier's across its outer tenth, as snow_cover_at() blends them; 1e6 where no map answers (nothing resolved).
float snow_map_cell_at(vec3 p_world_pos) {
	float cell = 1e6;
	if (snow_world_rect.z > 0.0) {
		vec2 wuv = (p_world_pos.xz - snow_world_rect.xy) / snow_world_rect.zw;
		if (all(greaterThanEqual(wuv, vec2(0.0))) && all(lessThanEqual(wuv, vec2(1.0)))) {
			cell = snow_world_rect.z / float(textureSize(snow_world_map, 0).x);
		}
	}
	if (snow_map_rect.z > 0.0) {
		vec2 nuv = (p_world_pos.xz - snow_map_rect.xy) / snow_map_rect.zw;
		vec2 ne = min(nuv, 1.0 - nuv);
		float nw = snow_world_rect.z > 0.0 ? clamp(min(ne.x, ne.y) * 10.0, 0.0, 1.0) : step(0.0, min(ne.x, ne.y));
		if (nw > 0.0) {
			cell = mix(min(cell, 1e4), snow_map_rect.z / float(textureSize(snow_map, 0).x), nw);
		}
	}
	return cell;
}

// The snowpack at a world position: (covered share, albedo, melt water, 1 where a pack answers). The world tier
// (the coarse pack over the whole terrain), then the near square over it, faded in across its outer tenth.
vec4 snow_cover_at(vec3 p_world_pos) {
	vec4 s = vec4(0.0);
	bool have = false;
	float under = 0.0;
	float crown = 0.0;
	float crown_load = 0.0;
	float cell = 1.0; // m, the cell of the map that answers (blended across the square's fade)
	if (!snow_near_lies && !snow_world_lies) {
		return vec4(0.0, 0.85, 0.0, 0.0); // both only when both are bare: the near square hides the world tier's snow
	}
	if (snow_world_rect.z > 0.0) {
		vec2 wuv = (p_world_pos.xz - snow_world_rect.xy) / snow_world_rect.zw;
		if (all(greaterThanEqual(wuv, vec2(0.0))) && all(lessThanEqual(wuv, vec2(1.0)))) {
			s = snow_map_bspline(snow_world_map, wuv);
			cell = snow_world_rect.z / float(textureSize(snow_world_map, 0).x);
			have = true;
		}
	}
	if (snow_map_rect.z > 0.0) {
		vec2 nuv = (p_world_pos.xz - snow_map_rect.xy) / snow_map_rect.zw;
		vec2 ne = min(nuv, 1.0 - nuv);
		// With no world tier there is nothing outside the square: no data there, not its edge stretched out.
		float nw = snow_world_rect.z > 0.0 ? clamp(min(ne.x, ne.y) * 10.0, 0.0, 1.0) : step(0.0, min(ne.x, ne.y));
		if (nw > 0.0) {
			vec2 half_texel = 0.5 / vec2(textureSize(snow_map, 0));
			s = mix(s, snow_map_bspline(snow_map, nuv), nw);
			cell = mix(have ? cell : 1.0, snow_map_rect.z / float(textureSize(snow_map, 0).x), nw);
			have = true;
			// Shelter: well under the surface the pack lies on (a roof, an overhang) stays bare; well above it,
			// in a tree crown, the snow is what the canopy holds (docs/ideas/snow.md, follow-ups).
			vec4 c = textureLod(snow_catch_map, clamp(nuv, half_texel, 1.0 - half_texel), 0.0);
			if (c.a > 0.5) {
				float dy = p_world_pos.y - c.r;
				// Only under a roof, an overhang or water (alpha 100 up): elsewhere the cell's surface is the ground's
				// mean, and the drawn ground's hollows lie under it.
				under = (1.0 - smoothstep(-0.8, -0.4, dy)) * step(100.0, c.a) * nw;
				crown = smoothstep(1.5, 3.0, dy) * step(0.05, c.b) * nw;
				crown_load = max(c.g, 0.0);
			}
		}
	}
	if (!have) {
		return vec4(0.0, 0.85, 0.0, 0.0);
	}
	if (s.r <= 0.0 && crown * crown_load <= 0.0) {
		return vec4(0.0, s.g, clamp(s.b, 0.0, 1.0), 1.0); // bare here: the drifts below only scale the depth
	}
	// Snow-covered fraction from depth and density, Niu and Yang (2007):
	// tanh(depth / (2.5 z0 (rho / rho_new)^m)), rho_new 100 kg/m3, m 1. Their z0 of 0.01 m is a model cell's: it
	// holds the cell's spread of depths. Here that spread is drawn (snow_subgrid), so what is left is the ground's
	// own roughness under the pixel (grains, clods, small stones): z0 0.004 m.
	float cover = tanh(max(s.r, 0.0) * snow_subgrid(p_world_pos, cell) / (0.01 * max(s.a * 10.0, 0.5))) * (1.0 - under);
	// A crown shows its load: half its capacity whitens the upward needles.
	cover = mix(cover, min(crown_load * 2.0, 1.0), crown);
	return vec4(cover, s.g, clamp(s.b, 0.0, 1.0), 1.0);
}

// The snowpack's depth (m) and density (kg/m3) at a world position, (0, 0) where no pack answers: the near square
// over the world tier, as snow_cover_at() reads them. For what the pack's weight does (plants pressed under it).
vec2 snow_pack_at(vec3 p_world_pos) {
	if (!snow_near_lies && !snow_world_lies) {
		return vec2(0.0);
	}
	vec4 s = vec4(0.0);
	if (snow_world_rect.z > 0.0) {
		vec2 wuv = (p_world_pos.xz - snow_world_rect.xy) / snow_world_rect.zw;
		if (all(greaterThanEqual(wuv, vec2(0.0))) && all(lessThanEqual(wuv, vec2(1.0)))) {
			vec2 wh = 0.5 / vec2(textureSize(snow_world_map, 0));
			s = textureLod(snow_world_map, clamp(wuv, wh, 1.0 - wh), 0.0);
		}
	}
	if (snow_map_rect.z > 0.0) {
		vec2 nuv = (p_world_pos.xz - snow_map_rect.xy) / snow_map_rect.zw;
		vec2 ne = min(nuv, 1.0 - nuv);
		float nw = snow_world_rect.z > 0.0 ? clamp(min(ne.x, ne.y) * 10.0, 0.0, 1.0) : step(0.0, min(ne.x, ne.y));
		if (nw > 0.0) {
			vec2 half_texel = 0.5 / vec2(textureSize(snow_map, 0));
			s = mix(s, textureLod(snow_map, clamp(nuv, half_texel, 1.0 - half_texel), 0.0), nw);
		}
	}
	return vec2(max(s.r, 0.0), max(s.a, 0.0) * 1000.0);
}

// How far a pack's weight presses a plant over, 0 to 1 (docs/ideas/world-links.md, snow on plants): the load
// rho g d against the stems' stiffness. Settled snow lays herbs and grasses flat (the snow press of alpine
// swards, Koerner 2003, "Alpine Plant Life", ch. 3) from about 0.3 kPa; stiffer dwarf shrubs bow under more
// (p_stiffness over the grass's, bending going as its square). A dusting presses nothing.
float snow_press(vec2 p_pack, float p_stiffness) {
	float load = p_pack.y * 9.81 * p_pack.x; // Pa
	return smoothstep(0.0, 1.0, load / (300.0 * max(p_stiffness * p_stiffness, 0.05))) * smoothstep(0.02, 0.06, p_pack.x);
}

// The share of the drawn ground at a world position that is the cliff kit's recess (WorldGround.recess_at): a steep
// face set back behind rock pillars, seen only through the joints between them. The pack lies on the pillars' tops,
// not on the face behind them, so the ground's material leaves it bare. The catch map's blue holds it negated (its
// canopy closure elsewhere); 0 outside the near square.
float snow_recess_at(vec3 p_world_pos) {
	if (snow_map_rect.z <= 0.0) {
		return 0.0;
	}
	vec2 nuv = (p_world_pos.xz - snow_map_rect.xy) / snow_map_rect.zw;
	if (any(lessThan(nuv, vec2(0.0))) || any(greaterThan(nuv, vec2(1.0)))) {
		return 0.0;
	}
	vec2 half_texel = 0.5 / vec2(textureSize(snow_map, 0));
	vec4 c = textureLod(snow_catch_map, clamp(nuv, half_texel, 1.0 - half_texel), 0.0);
	return c.a > 0.5 ? clamp(-c.b, 0.0, 1.0) : 0.0;
}

// How exposed to the wind the ground at a world position is, 0 to 1 (SnowCover3D's Winstral Sx below 0, ramped over
// its 15 degrees): the catch map's green holds it negated where no canopy stands (the canopy's load elsewhere); 0
// outside the near square, whose 16 m world tier has no Sx.
float snow_exposure_at(vec3 p_world_pos) {
	if (snow_map_rect.z <= 0.0) {
		return 0.0;
	}
	vec2 nuv = (p_world_pos.xz - snow_map_rect.xy) / snow_map_rect.zw;
	if (any(lessThan(nuv, vec2(0.0))) || any(greaterThan(nuv, vec2(1.0)))) {
		return 0.0;
	}
	vec2 half_texel = 0.5 / vec2(textureSize(snow_map, 0));
	vec4 c = textureLod(snow_catch_map, clamp(nuv, half_texel, 1.0 - half_texel), 0.0);
	return c.a > 0.5 ? clamp(-c.g, 0.0, 1.0) : 0.0;
}

// Surface hoar on the pack's top at a world position (mm; SnowCover3D hoar_enabled): the catch map's alpha is
// 1 + mm / 10 where the cover answers. None on what lies well under or above that top (a roof's underside, a
// crown).
float snow_hoar_at(vec3 p_world_pos) {
	if (snow_map_rect.z <= 0.0) {
		return 0.0;
	}
	vec2 nuv = (p_world_pos.xz - snow_map_rect.xy) / snow_map_rect.zw;
	if (any(lessThan(nuv, vec2(0.0))) || any(greaterThan(nuv, vec2(1.0)))) {
		return 0.0;
	}
	vec2 half_texel = 0.5 / vec2(textureSize(snow_map, 0));
	vec4 c = textureLod(snow_catch_map, clamp(nuv, half_texel, 1.0 - half_texel), 0.0);
	float hoar = mod(c.a, 100.0) - 1.0; // alpha: 1 + cm of hoar, plus 100 under shelter
	if (hoar <= 0.0) {
		return 0.0;
	}
	float dy = p_world_pos.y - c.r;
	float below = c.a >= 100.0 ? smoothstep(-0.8, -0.4, dy) : 1.0;
	return hoar * 10.0 * below * (1.0 - smoothstep(1.0, 1.5, dy));
}
)";
	} else {
		code += "float snow_hoar_at(vec3 p_world_pos) {\n\treturn 0.0;\n}\n";
		code += "float snow_map_cell_at(vec3 p_world_pos) {\n\treturn 1e6;\n}\n";
		code += "float snow_recess_at(vec3 p_world_pos) {\n\treturn 0.0;\n}\n";
		code += "float snow_exposure_at(vec3 p_world_pos) {\n\treturn 0.0;\n}\n";
	}
	code += R"(
// Snow weight on a surface from the covered share. Snow slides off past p_max_slope (its angle of repose) and
// holds fully 20 degrees below (p_geo_normal, world). Thin snow settles first on the flattest facets of the
// detail normal (p_normal, world) and leaves the steeper ones bare (the local stability test of Fearing 2000,
// per facet): the covered share goes to the facets that face up the most, so the surface's detail shows
// through in patches; near full cover it buries them.
float snow_cover_weight(float p_cover, float p_max_slope, vec3 p_geo_normal, vec3 p_normal) {
	float cos_max = min(cos(radians(p_max_slope)), 0.999);
	float hold = smoothstep(cos_max, cos(radians(max(p_max_slope - 20.0, 0.0))), p_geo_normal.y);
	float cover = clamp(p_cover, 0.0, 1.0);
	float flat_share = clamp(1.0 - (1.0 - p_normal.y) / 0.3, 0.0, 1.0);
	return hold * max(smoothstep(1.0 - 1.2 * cover, 1.2 - 1.2 * cover, flat_share), smoothstep(0.9, 1.0, cover));
}

// The same at a point (p_pos, world) on a face whose large-scale normal is p_face_normal (world: the heightfield's
// own, where relief displaced the mesh into ledges and the mesh normal is a tread's). On steep ground (rock faces, whose ledges and bed tops are the flattest facets)
// thin snow does not line every ledge end to end: wind scours the exposed lips and loads the lee, and a ledge holds
// it only where it is broad enough, so it lies in broken patches a few metres long that differ from bed to bed
// (Mott et al. 2010, small-scale snow on steep rock; Sommer et al. 2015, snow on steep alpine faces). A value noise
// stretched along the face (6 m across, 2.5 m up) sets which patches hold; they fill as the cover grows. Gentle ground (the face normal within 23 degrees of up) is as before.
float snow_patch_noise(vec3 p_p) {
	vec3 i = floor(p_p);
	vec3 f = fract(p_p);
	f = f * f * (3.0 - 2.0 * f);
	float r[8];
	for (int k = 0; k < 8; k++) {
		vec3 c = i + vec3(float(k & 1), float((k >> 1) & 1), float((k >> 2) & 1));
		r[k] = fract(sin(dot(c, vec3(127.1, 311.7, 74.7))) * 43758.5453);
	}
	return mix(mix(mix(r[0], r[1], f.x), mix(r[2], r[3], f.x), f.y), mix(mix(r[4], r[5], f.x), mix(r[6], r[7], f.x), f.y), f.z);
}

float snow_cover_weight(float p_cover, float p_max_slope, vec3 p_geo_normal, vec3 p_normal, vec3 p_pos, vec3 p_face_normal, float p_footprint) {
	float w = snow_cover_weight(p_cover, p_max_slope, p_geo_normal, p_normal);
	float steep = 1.0 - smoothstep(0.8, 0.92, p_face_normal.y);
	if (steep <= 0.0 || w <= 0.0) {
		return w;
	}
	float cover = clamp(p_cover, 0.0, 1.0);
	// Each octave only where a pixel resolves it (two pixels to its lattice up the face, Nyquist): finer, it prints
	// a white speckle over a distant face, and the patches give way to their mean, the share of the face that holds.
	float fine = 1.0 - smoothstep(0.3, 0.6, p_footprint);
	float coarse = 1.0 - smoothstep(0.6, 1.25, p_footprint);
	float v = 0.65 * snow_patch_noise(vec3(p_pos.x / 6.0, p_pos.y / 2.5, p_pos.z / 6.0)) + 0.35 * mix(0.5, snow_patch_noise(vec3(p_pos.x / 2.0, p_pos.y / 1.2, p_pos.z / 2.0) + 31.0), fine);
	// The noise stands in for scour and lee loading the map does not resolve. Where its cells are finer than the
	// patches (a 1 m near square), the map's own drift, scour and slides already lay the snow along the face's
	// ribs and hollows, and the noise would only print a fixed camouflage over them: each octave counts as in
	// snow_subgrid(), by its lattice against the cell.
	// The map is drawn straight down (XZ), so on a face its cell spans cell / cos(slope) along the face: one 1 m
	// cell on a 75 degree wall covers about 4 m of its height, and the map's bilinear ramps between cells print as
	// smooth white streaks down the wall (the stretch of any planar projection on steep ground: Geiss 2007, GPU
	// Gems 3 ch. 1). The patches stand in for what the map no longer resolves there.
	float cell = snow_map_cell_at(p_pos) / max(p_face_normal.y, 0.05);
	float gate = 0.65 * clamp(2.0 - 6.0 / cell, 0.0, 1.0) + 0.35 * clamp(2.0 - 2.0 / cell, 0.0, 1.0);
	// Held where the noise is over 1.05 - 0.6 cover: a few patches at half cover, about two thirds of the ledges'
	// length under a full cover (the snow that slides off a face is what loads its ledges, but the wind scours the
	// lips of a face whatever the season: a bedded face under deep snow is lined, not ruled).
	float bare = 1.05 - 0.6 * cover;
	// The share of the face over the threshold, sampled from the noise itself (1 - smoothstep(0.2, 0.8, bare) within
	// 0.02 of it over 200000 points).
	float patch = mix(1.0 - smoothstep(0.2, 0.8, bare), smoothstep(bare - 0.05, bare + 0.05, v), coarse);
	return w * mix(1.0, patch, steep * gate);
}

// Snow over a surface: albedo from the pack's age, ice F0 0.018 (specular 0.335, as F0 = 0.16 specular squared),
// rough when dry and smoother wet.
void snow_cover_apply(float p_snow, float p_albedo, float p_wet, inout vec3 r_albedo, inout float r_roughness, inout float r_metallic, inout float r_specular) {
	r_albedo = mix(r_albedo, vec3(p_albedo), p_snow);
	r_roughness = mix(r_roughness, mix(0.7, 0.35, p_wet), p_snow);
	r_metallic = mix(r_metallic, 0.0, p_snow);
	r_specular = mix(r_specular, 0.335, p_snow);
}

// Snow sparkle (docs/ideas/snow.md, stage 5; the same function is in scene_raytracing_raygen.glsl and
// SnowSurface3D's shader). A share of the ice grains are smooth facets tilted at random (GGX, alpha 0.4)
// that flash where they mirror a light. Counted per cell of the pixel's footprint (Zirr and Kaplanyan 2016;
// Deliot and Belcour 2023, reduced to one facet per cell): a cell holding n grains has a facet with chance
// min(share n, 1) covering share / chance of it, fading as more facets share the cell. Returns the facet's
// normal and its weight (0: none).
vec4 snow_glint(vec3 p_pos, vec3 p_n, float p_footprint, float p_hoar) {
	// Surface hoar (p_hoar, mm): its crystals are flat ice plates and feathers a few mm to cm across, standing
	// on the snow (Colbeck 1988; Lang et al. 1984), each one a mirror. Over hoar, the cell is the crystal's size,
	// most crystals show a smooth face, and a share hf of the facets are plates set every way, their normals
	// spread evenly over the sky up to 60 degrees off the snow's (past that the coat's grazing Fresnel would only
	// darken the snow under it): far fewer, larger and brighter glints than the grains', from any sun.
	float hf = smoothstep(0.5, 4.0, p_hoar);
	float grain = max(0.002, 0.0006 * p_hoar);
	float share = mix(0.25, 0.35, hf);
	float level = floor(max(log2(max(p_footprint, grain) / grain), 0.0));
	if (level > 5.0) {
		return vec4(p_n, 0.0);
	}
	float cell = grain * exp2(level);
	ivec3 q = ivec3(floor(p_pos / cell));
	uint h = (uint(q.x) * 73856093u) ^ (uint(q.y) * 19349663u) ^ (uint(q.z) * 83492791u) ^ (uint(level) * 2654435761u);
	h ^= h >> 16u;
	h *= 0x7feb352du;
	h ^= h >> 15u;
	h *= 0x846ca68bu;
	h ^= h >> 16u;
	float r0 = float(h & 0x3ffu) / 1023.0;
	float r1 = float((h >> 10u) & 0x3ffu) / 1024.0;
	float r2 = float((h >> 20u) & 0x3ffu) / 1023.0;
	float grains = exp2(2.0 * level);
	float chance = min(share * grains, 1.0);
	if (r0 >= chance) {
		return vec4(p_n, 0.0);
	}
	float ct;
	if (r0 < chance * hf) {
		ct = mix(0.5, 1.0, r1);
	} else {
		float tan2 = 0.16 * r1 / max(1.0 - r1, 1e-3);
		ct = inversesqrt(1.0 + tan2);
	}
	float st = sqrt(max(1.0 - ct * ct, 0.0));
	vec3 t = normalize(cross(p_n, abs(p_n.y) < 0.99 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0)));
	vec3 b = cross(p_n, t);
	float phi = 6.2831853 * r2;
	vec3 f = normalize(p_n * ct + (t * cos(phi) + b * sin(phi)) * st);
	return vec4(f, share / chance / sqrt(max(share * grains, 1.0)));
}

// Sparkle on dry snow: the facet is a second, near-mirror lobe (the coat's, which takes NORMAL before
// NORMAL_MAP as its normal) weighted by the share of the pixel it covers, so the snow's own shading keeps its
// normal: NORMAL becomes the facet and NORMAL_MAP is solved to land back on the snow's normal. Ice F0 0.018 is
// 0.45 of the coat's 0.04. A film of melt water smooths the grains away. Call last, with the fragment's
// NORMAL, NORMAL_MAP, NORMAL_MAP_DEPTH, CLEARCOAT and CLEARCOAT_ROUGHNESS; p_footprint is the pixel's size in
// metres at the surface.
void snow_glint_apply(vec3 p_world_pos, vec3 p_geo_normal, float p_footprint, float p_snow, float p_wet, mat4 p_view, vec3 p_tangent, vec3 p_binormal, inout vec3 r_normal, inout vec3 r_normal_map, inout float r_normal_map_depth, inout float r_clearcoat, inout float r_clearcoat_roughness) {
	vec4 g = snow_glint(p_world_pos, p_geo_normal, p_footprint, snow_hoar_at(p_world_pos));
	float gw = g.w * step(0.5, p_snow) * (1.0 - smoothstep(0.05, 0.3, p_wet));
	if (gw <= 0.0) {
		return;
	}
	vec2 nm = r_normal_map.xy * 2.0 - 1.0;
	vec3 base = normalize(mix(r_normal, p_tangent * nm.x + p_binormal * nm.y + r_normal * sqrt(max(0.0, 1.0 - dot(nm, nm))), r_normal_map_depth));
	vec3 f = normalize((p_view * vec4(g.xyz, 0.0)).xyz);
	mat3 tbf = mat3(p_tangent, p_binormal, f);
	if (abs(determinant(tbf)) > 1e-3) {
		vec3 k = inverse(tbf) * base;
		if (k.z > 0.0) {
			k /= length(k);
			r_normal = f;
			r_normal_map = vec3(k.xy * 0.5 + 0.5, 1.0);
			r_normal_map_depth = 1.0;
			r_clearcoat = 0.45 * gw;
			r_clearcoat_roughness = 0.5;
		}
	}
}

// Exact sparkle under the path tracer (docs/ideas/snow.md, follow-up 5; the same function is in
// scene_raytracing_raygen.glsl and SnowSurface3D's shader): the facet of the 2 mm grain at a point. Every grain
// is an ice facet, its normal GGX-tilted (alpha 0.4); a pixel's samples land on different grains, so the path
// tracer integrates the footprint's own facets (the reference Jakob et al. 2014 and Yan et al. 2014 measure
// their counting models against), at any distance and on any bounce.
vec3 snow_grain_facet(vec3 p_pos, vec3 p_n, float p_hoar) {
	// Over surface hoar (p_hoar, mm), crystal-sized cells, a share hf of them plates set every way (as snow_glint).
	float hf = smoothstep(0.5, 4.0, p_hoar);
	float grain = max(0.002, 0.0006 * p_hoar);
	ivec3 q = ivec3(floor(p_pos / grain));
	uint h = (uint(q.x) * 73856093u) ^ (uint(q.y) * 19349663u) ^ (uint(q.z) * 83492791u);
	h ^= h >> 16u;
	h *= 0x7feb352du;
	h ^= h >> 15u;
	h *= 0x846ca68bu;
	h ^= h >> 16u;
	float r1 = float(h & 0xffffu) / 65536.0;
	float r2 = float(h >> 16u) / 65536.0;
	uint h2 = h * 0x9e3779b9u;
	h2 ^= h2 >> 15u;
	float ct;
	if (float(h2 & 0xffffu) / 65536.0 < hf) {
		ct = mix(0.5, 1.0, r1);
	} else {
		float tan2 = 0.16 * r1 / max(1.0 - r1, 1e-4);
		ct = inversesqrt(1.0 + tan2);
	}
	float st = sqrt(max(1.0 - ct * ct, 0.0));
	vec3 t = normalize(cross(p_n, abs(p_n.y) < 0.99 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0)));
	vec3 b = cross(p_n, t);
	float phi = 6.2831853 * r2;
	return normalize(p_n * ct + (t * cos(phi) + b * sin(phi)) * st);
}

// snow_glint_apply that also owns the snow's specular (call it in place of snow_glint_apply): under the path
// tracer the base specular lies on the facet of the grain hit (SPECULAR_NORMAL, view space; the diffuse keeps
// NORMAL) at the facet's own roughness; elsewhere as above. No setting picks between the two: with the grid still
// reachable, every hit shader would carry the coat lobe it needs, snow or not (docs/ideas/snow.md).
void snow_glint_apply_specular(vec3 p_world_pos, vec3 p_geo_normal, float p_footprint, float p_snow, float p_wet, mat4 p_view, vec3 p_tangent, vec3 p_binormal, inout vec3 r_normal, inout vec3 r_normal_map, inout float r_normal_map_depth, inout float r_clearcoat, inout float r_clearcoat_roughness, inout float r_roughness, inout vec3 r_specular_normal) {
	if (!IN_PATH_TRACER) {
		snow_glint_apply(p_world_pos, p_geo_normal, p_footprint, p_snow, p_wet, p_view, p_tangent, p_binormal, r_normal, r_normal_map, r_normal_map_depth, r_clearcoat, r_clearcoat_roughness);
		return;
	}
	float gw = step(0.5, p_snow) * (1.0 - smoothstep(0.05, 0.3, p_wet));
	if (gw <= 0.0) {
		return;
	}
	r_specular_normal = normalize((p_view * vec4(snow_grain_facet(p_world_pos, p_geo_normal, snow_hoar_at(p_world_pos)), 0.0)).xyz);
	r_roughness = mix(r_roughness, 0.22, gw);
}
)";
	return code;
}

// The sunlight water mirrors onto a surface (docs/ideas/water-light.md): from the point back down the ray that still
// water mirrors to where it left the water, one read there of the light thrown up (WaterLightMap: its four channels are
// four heights over the water, blended between), and the sun's shadow at that point of the water, not at the surface.
// That also keeps the light off what stands on land: the ground over the water's level shades that point.
String BaseMaterial3D::get_water_light_shader_code() {
	return R"(
global uniform sampler2D water_light_map : filter_linear_mipmap, repeat_enable;
global uniform vec4 water_light_ray; // xyz the way still water mirrors the sunlight, w the water's level (m)
global uniform vec4 water_light_sun_light; // rgb the sun's light, w the share of it the water mirrors
global uniform vec4 water_light_bounds; // where the water is: xy its middle (world xz), zw half its size
global uniform vec4 water_light_crest; // x how high the waves reach over the level (m)

// The sunlight mirrored by water onto a point with a normal (both in world space): times the albedo, it is EMISSION.
vec3 water_light(vec3 p_world, vec3 p_normal) {
	if (water_light_sun_light.w <= 0.0) {
		return vec3(0.0);
	}
	float height = p_world.y - water_light_ray.w;
	vec2 from = p_world.xz - water_light_ray.xz * (height / water_light_ray.y);
	// The map repeats every 8 m, turned so that it does not line up with walls along the axes. Read before the returns
	// that differ from pixel to pixel: its mip level comes from the neighbours.
	vec4 thrown = texture(water_light_map, vec2(0.1 * from.x - 0.075 * from.y, 0.075 * from.x + 0.1 * from.y));
	float facing = -dot(p_normal, water_light_ray.xyz);
	vec2 off = abs(from - water_light_bounds.xy);
	if (height <= 0.0 || facing <= 0.0 || off.x > water_light_bounds.z || off.y > water_light_bounds.w) {
		return vec3(0.0);
	}
	// Its channels lie 0.25, 0.71, 2 and 5.7 m over the water; nearer to it and farther off the light evens out.
	float at = log2(height * 4.0) * (2.0 / 3.0);
	vec4 share = clamp(1.0 - abs(vec4(0.0, 1.0, 2.0, 3.0) - at), 0.0, 1.0);
	share.x = at < 0.0 ? height * 4.0 : share.x;
	share.w = at > 3.0 ? 5.6569 / height : share.w;
	float light = dot(thrown, share) + water_light_sun_light.w * (1.0 - dot(share, vec4(1.0)));
	// Is the sun seen from there? Asked where its ray passes the crests, or waves would shade the water they are part of.
	vec3 lit = vec3(from.x, water_light_ray.w, from.y) + vec3(-water_light_ray.x, water_light_ray.y, -water_light_ray.z) * (water_light_crest.x / water_light_ray.y);
	return water_light_sun_light.rgb * (light * facing) * sun_visibility_off_screen(lit);
}
)";
}

String BaseMaterial3D::get_wetness_shader_code() {
	return get_wetness_functions_code(true);
}

// Camera cut-out (docs/ideas/engine-gaps-from-game.md, D): a soft hole through whatever stands between the camera and
// the player, as top-down games cut walls and roofs away (Diablo IV, Baldur's Gate 3). The global camera_cutout holds
// the player's chest (world) and the hole's radius (m; 0 = none), camera_cutout_floor the lowest height cut (the
// player's feet, so the ground before them stays). A surface is cut inside the cylinder round the line from the camera
// to the target (along the view for an orthographic camera), nearer than half a metre before the target, above the
// floor, with soft edges drawn by an ordered dither that TAA and upscalers resolve into a smooth fade. Shadows keep the
// cut geometry. The path tracer starts its camera rays past the same cut (scene_raytracing_raygen.glsl).
String BaseMaterial3D::get_camera_cutout_functions_code() {
	return R"(
global uniform vec4 camera_cutout; // the target (world: the player's chest) and the hole's radius (m); 0 = none
global uniform float camera_cutout_floor; // the lowest height cut (world m: the player's feet)

// How far inside the cut a point is (0..1): the same lines as the path tracer's rt_cutout_weight().
float camera_cutout_weight(vec3 p_world, vec3 p_target, vec3 p_axis, float p_radius, float p_floor) {
	vec3 q = p_world - p_target;
	float rel = dot(q, p_axis);
	float d = length(q - p_axis * rel);
	return (1.0 - smoothstep(0.7 * p_radius, p_radius, d)) * (1.0 - smoothstep(-1.5, -0.5, rel)) * smoothstep(p_floor, p_floor + 0.3, p_world.y);
}

bool camera_cutout_discard(vec3 p_world, mat4 p_inv_view, mat4 p_projection, vec2 p_frag) {
	if (IN_PATH_TRACER || !CAMERA_CUTOUT_REACH) {
		// The path tracer's camera rays start past the cut (raygen), its hit shaders never cut; and a draw the cut
		// cannot reach compiles the discard out (CAMERA_CUTOUT_REACH, a pipeline constant), keeping early depth tests.
		return false;
	}
	vec3 target = camera_cutout.xyz;
	vec3 axis = p_projection[3][3] == 1.0 ? -p_inv_view[2].xyz : normalize(target - p_inv_view[3].xyz);
	float w = camera_cutout_weight(p_world, target, normalize(axis), camera_cutout.w, camera_cutout_floor);
	if (w <= 0.0) {
		return false;
	}
	// A 4 x 4 Bayer threshold (Bayer 1973).
	ivec2 b = ivec2(p_frag) & ivec2(3);
	const float bayer[16] = float[](0.0, 8.0, 2.0, 10.0, 12.0, 4.0, 14.0, 6.0, 3.0, 11.0, 1.0, 9.0, 15.0, 7.0, 13.0, 5.0);
	return w > (bayer[b.y * 4 + b.x] + 0.5) / 16.0;
}
)";
}

String BaseMaterial3D::get_camera_cutout_shader_code() {
	return get_camera_cutout_functions_code();
}

String BaseMaterial3D::get_surface_rain_shader_code() {
	return get_rain_functions_code(true) + get_surface_rain_functions_code(false);
}

String BaseMaterial3D::get_snow_shader_code() {
	return get_snow_functions_code(true);
}

String BaseMaterial3D::get_mud_functions_code() {
	// The vehicle's frame (world to vehicle rows), its wheels (centre, radius), their tread fill and thrown spray, the
	// belly (chassis bottom y, mud line m, wetness 0..1) and the clay's colour, written by PhysXVehicle3D at fixed slots
	// that the path tracer reads too (scene_raytracing_raygen.glsl, VMUD_SLOT_*).
	String code = R"(instance uniform vec4 mud_frame0 : instance_index(0);
instance uniform vec4 mud_frame1 : instance_index(1);
instance uniform vec4 mud_frame2 : instance_index(2);
instance uniform vec4 mud_wheel0 : instance_index(3);
instance uniform vec4 mud_wheel1 : instance_index(4);
instance uniform vec4 mud_wheel2 : instance_index(5);
instance uniform vec4 mud_wheel3 : instance_index(6);
instance uniform vec4 mud_fill : instance_index(7);
instance uniform vec4 mud_spray : instance_index(8);
instance uniform vec4 mud_body : instance_index(9);
instance uniform vec4 mud_color : instance_index(10);
instance uniform vec4 mud_splat : instance_index(11);
global uniform sampler2D vehicle_mud_splats;

)";
	code += R"(// Mud on a vehicle's body (docs/ideas/mud.md, stage 3b), the same lines in material.cpp and scene_raytracing_raygen.glsl.
// Off-road games keep an accumulation level per region and let it threshold a splat mask, so mud lands as flecks and
// grows into a cake. Here the regions are the vehicle's own (each tyre's tread, the spray each wheel throws up its arch
// and back along the body, the belly up to the deepest it sat in mud), in the vehicle's frame (x across, y up, z forward,
// m), and the mask is an object-space noise: no authored mask, no UVs, the same in both renderers.
float vmud_hash(vec3 p_c) {
	uvec3 q = uvec3(ivec3(p_c));
	uint h = (q.x * 73856093u) ^ (q.y * 19349663u) ^ (q.z * 83492791u);
	h ^= h >> 16u;
	h *= 0x7feb352du;
	h ^= h >> 15u;
	h *= 0x846ca68bu;
	h ^= h >> 16u;
	return float(h & 0xffffu) / 65535.0;
}
float vmud_noise(vec3 p_p) {
	vec3 i = floor(p_p);
	vec3 f = fract(p_p);
	f = f * f * (3.0 - 2.0 * f);
	float a = mix(vmud_hash(i), vmud_hash(i + vec3(1.0, 0.0, 0.0)), f.x);
	float b = mix(vmud_hash(i + vec3(0.0, 1.0, 0.0)), vmud_hash(i + vec3(1.0, 1.0, 0.0)), f.x);
	float c = mix(vmud_hash(i + vec3(0.0, 0.0, 1.0)), vmud_hash(i + vec3(1.0, 0.0, 1.0)), f.x);
	float d = mix(vmud_hash(i + vec3(0.0, 1.0, 1.0)), vmud_hash(i + vec3(1.0, 1.0, 1.0)), f.x);
	return mix(mix(a, b, f.y), mix(c, d, f.y), f.z);
}
// The splat field, 0..1: splashes of about 6 cm with 2 cm drops; the drops fade to their mean over a footprint p_fw (m)
// that cannot hold them.
float vmud_splat(vec3 p_p, float p_fw) {
	float fine = mix(vmud_noise(p_p * 48.0 + 17.0), 0.5, smoothstep(0.004, 0.015, p_fw));
	return 0.6 * vmud_noise(p_p * 16.0) + 0.4 * fine;
}
// One wheel (p_w: centre, radius; its tread fill and thrown spray, 0..1).
float vmud_wheel(vec3 p_p, vec4 p_w, float p_fill, float p_spray) {
	if (p_w.w <= 0.0) {
		return 0.0;
	}
	vec3 q = (p_p - p_w.xyz) / p_w.w;
	float rho = length(q.yz);
	// The tyre: its tread packed as full as the fill, the sidewall a little less.
	float tyre = p_fill * (1.0 - smoothstep(1.0, 1.06, rho)) * (1.0 - smoothstep(0.55, 0.7, abs(q.x))) * mix(0.55, 1.0, smoothstep(0.6, 0.9, rho));
	// The spray: thrown off the top and back of the tread, up the arch and back along the lower body, thinning outwards
	// (as far as about 1.5 m behind and 0.8 m above a 35 cm wheel), heaviest low down.
	float e = length((q - vec3(0.0, 0.4, -1.2)) / vec3(2.2, 2.4, 4.4));
	float spray = p_spray * (1.0 - smoothstep(0.25, 1.0, e)) * mix(1.0, 0.6, smoothstep(0.0, 2.0, q.y));
	return max(tyre, spray);
}
// The accumulation level at p_p (0 clean, 1 caked). p_body: chassis bottom (y), mud line above it (m).
// A leg (mud stage 4e), p_p in its shin's frame (x across, y up from the sole, z forward; see vmud_at()); p_leg: mud
// line above the sole (m), shin length (m), shin radius (m), flecks (0..1). The boot below the ankle reaches forward
// to the toe.
float vmud_leg(vec3 p_p, vec4 p_leg) {
	if (p_leg.x <= 0.0 && p_leg.w <= 0.0) {
		return 0.0;
	}
	float up = p_p.y;
	float boot = 1.0 - smoothstep(0.1, 0.16, up);
	// Within the shin (a little proud of it), or within the boot's footprint, reaching 22 cm forward to the toe.
	vec2 q = vec2(p_p.x, p_p.z - boot * clamp(p_p.z, 0.0, 0.14));
	float r = mix(1.3 * p_leg.z, 0.09, boot);
	float on = (1.0 - smoothstep(r, 1.4 * r, length(q))) * step(-0.06, up) * (1.0 - smoothstep(p_leg.y, p_leg.y + 0.04, up));
	if (on <= 0.0) {
		return 0.0;
	}
	// The line ragged round the leg and higher at the front (the toe throws it up the shin).
	float line = p_leg.x * (0.7 + 0.5 * vmud_noise(vec3(p_p.x * 30.0, 0.0, p_p.z * 30.0) + 61.0)) * (1.0 + 0.25 * smoothstep(-0.02, 0.05, p_p.z));
	float lvl = p_leg.x > 0.0 ? 1.0 - clamp((up - line) / (0.03 + 0.3 * p_leg.x), 0.0, 1.0) : 0.0;
	// Flecks thrown up the shin by the stride, thinning upwards.
	float fleck = p_leg.w * (1.0 - smoothstep(0.0, 0.4, up - line)) * smoothstep(0.72, 0.8, vmud_noise(p_p * 45.0 + 7.0));
	return on * max(lvl, fleck);
}
float vmud_seg(vec3 p_p, vec3 p_a, vec3 p_b) {
	vec3 ab = p_b - p_a;
	float t = clamp(dot(p_p - p_a, ab) / max(dot(ab, ab), 1e-8), 0.0, 1.0);
	return length(p_p - p_a - ab * t);
}
float vmud_level(vec3 p_p, vec4 p_w0, vec4 p_w1, vec4 p_w2, vec4 p_w3, vec4 p_fill, vec4 p_spray, vec4 p_body) {
	if (p_body.w > 0.5) {
		return vmud_leg(p_p, p_fill);
	}
	float lvl = 0.0;
	if (p_body.y > 0.0) {
		// Caked below the line, flecked above it, the line's edge ragged.
		float line = p_body.y * (0.7 + 0.6 * vmud_noise(vec3(p_p.x * 3.0, 0.0, p_p.z * 3.0) + 41.0));
		lvl = 1.0 - clamp((p_p.y - p_body.x - line) / (0.1 + 0.5 * p_body.y), 0.0, 1.0);
	}
	lvl = max(lvl, vmud_wheel(p_p, p_w0, p_fill.x, p_spray.x));
	lvl = max(lvl, vmud_wheel(p_p, p_w1, p_fill.y, p_spray.y));
	lvl = max(lvl, vmud_wheel(p_p, p_w2, p_fill.z, p_spray.z));
	lvl = max(lvl, vmud_wheel(p_p, p_w3, p_fill.w, p_spray.w));
	return lvl;
}
// Levels joined as an "or" of their shares of a full cake (1.25): a + b - a b / 1.25. Overlapping splats and runs
// merge into one cake with no seam or ridge where they meet (a plain or smooth maximum leaves one), and a cake already
// full stays full.
float vmud_join(float a, float b) {
	a = clamp(a, 0.0, 1.25);
	b = clamp(b, 0.0, 1.25);
	return a + b - a * b / 1.25;
}
// The level thresholds the splat field: a low level keeps only the splats' peaks, a full one covers all. The cake lies
// where the field f = splat + 1.2 level passes 1.075; its edge is a ramp p_w wide in f, at least 0.15 and wider where a
// footprint holds more of the field (a filtered step), so outlines stay smooth at any distance and in both renderers.
float vmud_cover_f(float p_f, float p_w) {
	return smoothstep(1.075 - 0.5 * p_w, 1.075 + 0.5 * p_w, p_f);
}
float vmud_cover(float p_level, float p_splat) {
	return p_level <= 0.0 ? 0.0 : vmud_cover_f(p_splat + 1.2 * p_level, 0.15);
}
// Desiccation cracks (mud round 11): drying clay shrinks against the panel it sticks to and splits into plates a few
// times as wide as the layer is thick (Groisman and Kaplan 1994); a layer under a critical thickness dries whole
// (Routh 2013), and the cracks open as it dries, the plates' edges curling up off the panel. The plates are cells of a
// cellular (Worley 1996) distance, F2 - F1, in the vehicle's frame, warped so they read as clay rather than foam.
vec2 vmud_cells(vec3 p_p) {
	vec3 i = floor(p_p);
	vec3 f = p_p - i;
	float d1 = 8.0;
	float d2 = 8.0;
	for (int z = -1; z <= 1; z++) {
		for (int y = -1; y <= 1; y++) {
			for (int x = -1; x <= 1; x++) {
				vec3 o = vec3(float(x), float(y), float(z));
				vec3 cc = i + o;
				vec3 jit = vec3(vmud_hash(cc + vec3(911.0, 0.0, 0.0)), vmud_hash(cc + vec3(0.0, 577.0, 0.0)), vmud_hash(cc + vec3(0.0, 0.0, 313.0)));
				float d = length(o + 0.1 + 0.8 * jit - f);
				if (d < d1) {
					d2 = d1;
					d1 = d;
				} else if (d < d2) {
					d2 = d;
				}
			}
		}
	}
	return vec2(d1, d2);
}
// At p_p (vehicle frame, m) for a cake p_h thick, p_dry dry (0..1) over a footprint p_fw: (the crack's share, the
// plate's curl, m).
vec2 vmud_crack(vec3 p_p, float p_h, float p_dry, float p_fw) {
	float on = smoothstep(0.0028, 0.0045, p_h) * smoothstep(0.45, 0.9, p_dry);
	if (on <= 0.0 || p_fw > 0.012) {
		return vec2(0.0);
	}
	const float CELL = 0.022;
	vec3 q = p_p / CELL + 0.35 * vec3(vmud_noise(p_p * 31.0 + 5.0), vmud_noise(p_p * 31.0 + 19.0), vmud_noise(p_p * 31.0 + 37.0));
	vec2 d = vmud_cells(q);
	// Half the distance between the two nearest plate centres' bisector, in m: how far to the plate's edge.
	float e = 0.5 * (d.y - d.x) * CELL;
	float w = 0.0006 * on;
	float fw = max(p_fw, 1e-4);
	// A filtered step over the footprint, faded where a pixel holds many plates.
	float open = (1.0 - smoothstep(w - 0.5 * fw, w + 0.5 * fw, e)) * (1.0 - smoothstep(0.004, 0.012, p_fw));
	float curl = 0.0007 * on * (1.0 - smoothstep(w, w + 0.005, e));
	return vec2(open, curl);
}
// The cake's relief (m): thicker where it lies deep (a splat's middle, below the mud line), lumpy, and with a lip a few
// mm wide just inside its edge where a splash's crown piles up; its edge a step.
float vmud_height(float p_f, float p_w, float p_level, float p_splat, vec3 p_p, float p_fw) {
	float c = vmud_cover_f(p_f, p_w);
	float lip = 1.0 - smoothstep(0.05, 0.35, p_f - 1.075);
	// Aggregate: grit of a few mm and the odd lump of a pebble or a root, fading over a footprint too wide to hold them.
	float grit = (vmud_noise(p_p * 260.0 + 11.0) - 0.5) * (1.0 - smoothstep(0.0015, 0.005, p_fw));
	// (two value noises on different, turned lattices: one alone thresholded this high leaves grid-aligned crosses)
	float ln = 0.5 * (vmud_noise(p_p * 70.0 + 29.0) + vmud_noise(vec3(0.8 * p_p.x + 0.6 * p_p.z, p_p.y, 0.8 * p_p.z - 0.6 * p_p.x) * 93.0 + 5.0));
	float lump = smoothstep(0.62, 0.78, ln) * (1.0 - smoothstep(0.004, 0.015, p_fw));
	return c * (0.002 + 0.0016 * clamp(p_level, 0.0, 1.25) + 0.002 * p_splat + 0.0015 * lip + 0.0005 * grit + 0.0012 * lump);
}
// A clod that stuck to the body (mud stage 4b; p_a: where, in the vehicle's frame, and its radius; p_b: its flight
// direction and amount): a splat spread along the flight, a short tail ahead of the hit and a shorter rim behind it.
float vmud_splat_one(vec3 p_p, vec4 p_a, vec4 p_b) {
	vec3 d = p_p - p_a.xyz;
	float along = dot(d, p_b.xyz);
	float e = length(d - along * p_b.xyz) / p_a.w + max(along, 0.0) / (2.5 * p_a.w) + max(-along, 0.0) / (0.7 * p_a.w);
	// A ragged rim (the splash's fingers) and a halo of droplets thrown past it, thresholded by the splat field. The
	// core is a dome, deepest in the middle.
	float rag = 0.75 + 0.5 * vmud_noise(p_p * 22.0 + 7.0);
	e *= rag;
	float core = 1.25 * (1.0 - smoothstep(0.3, 1.0, e));
	float halo = 0.5 * (1.0 - smoothstep(1.0, 2.2, e));
	float lvl = p_b.w * max(core, halo);
	// Drip runs: wet clay is thick, so it sags only a little way down the panel the clod hit, in a few short fat runs,
	// lumpy along their length, each ending in a bead. None from a clod that hit a roof or a floor.
	vec3 tn = cross(vec3(0.0, 1.0, 0.0), p_b.xyz);
	float tl = length(tn);
	if (d.y < 0.0 && tl > 0.3 && abs(dot(d, cross(tn, vec3(0.0, 1.0, 0.0)))) < 0.5 * p_a.w * tl) {
		float seed = dot(p_a.xyz, vec3(13.1, 7.7, 5.3));
		// The runs wander a little as they sag.
		float t = dot(d, tn) / tl + 0.006 * (vmud_noise(vec3(d.y * 35.0, seed, 7.5)) - 0.5);
		// Runs in lanes about 3 cm wide across the panel, about half of them with a run: each its own length and
		// width, so every splat drips a little whatever its seed.
		float u = t * 30.0;
		float lane = floor(u);
		float fu = fract(u) - 0.5;
		float has = step(0.45, vmud_hash(vec3(lane, seed, 1.0)));
		// From the splat's lower rim, 2 to 6 cm past it whatever the splat's size: clay is too stiff to run far.
		float run = 0.015 + 0.035 * vmud_hash(vec3(lane, seed, 5.0)) + 0.08 * p_a.w;
		// Measured from the ragged rim above it in its own column (where the dome thins out, e about 0.7 across the
		// splat's round), found in two steps since the rim's raggedness moves it; a lane past the splat's side has no
		// rim above it and no run.
		float rr = 0.7 * p_a.w / (0.75 + 0.5 * vmud_noise((p_p - vec3(0.0, d.y + 0.7 * p_a.w, 0.0)) * 22.0 + 7.0));
		float rim = sqrt(max(rr * rr - t * t, 0.0));
		rr = 0.68 * p_a.w / (0.75 + 0.5 * vmud_noise((p_p - vec3(0.0, d.y + rim, 0.0)) * 22.0 + 7.0));
		has *= step(abs(t), 0.9 * rr);
		rim = sqrt(max(rr * rr - t * t, 0.0));
		// A third of a run's length inside it, so the run grows out of the rim's thin edge with no gap.
		float down = max(-d.y - rim + 0.3 * run, 0.0) / run;
		float bead = exp(-pow((down - 1.15) / 0.1, 2.0));
		float lumpy = 0.14 * (vmud_noise(vec3(u * 2.0, d.y * 70.0, seed)) - 0.5);
		// Half its lane's width (0.2 to 0.33 of it), thinning as it runs, swelling at the bead.
		float half_w = (0.2 + 0.13 * vmud_hash(vec3(lane, seed, 9.0))) * (1.0 - 0.45 * down) + 0.14 * bead + lumpy;
		// Nothing inside the splat itself (it would show as ridges where the run meets the dome).
		float drip = has * (1.0 - smoothstep(half_w - 0.05, half_w, abs(fu))) * smoothstep(0.0, 0.3, down) * (1.0 - smoothstep(1.25, 1.31, down)) * (1.0 - smoothstep(0.35, 0.6, abs(t) / p_a.w));
		// Only past the cake's thick part (its halo of droplets aside): inside it a run would show its lane's edges
		// in the relief.
		lvl = vmud_join(lvl, (1.0 + 0.15 * bead) * p_b.w * drip * (1.0 - smoothstep(0.2, 0.6, p_b.w * core)));
	}
	return lvl;
}
// Spatter is drawn out along its flight (mud stage 4d): the direction out from the nearest wheel, the way its spray
// left the tread, with a faint vertical grain where it ran (stuck clods carry their own drip runs).
vec3 vmud_flow(vec3 p_p, vec4 p_w0, vec4 p_w1, vec4 p_w2, vec4 p_w3) {
	vec3 flow = vec3(0.0, -1.0, 0.0);
	float best = 1e9;
	vec4 w[4] = vec4[](p_w0, p_w1, p_w2, p_w3);
	for (int k = 0; k < 4; k++) {
		if (w[k].w > 0.0) {
			vec3 d = p_p - w[k].xyz;
			float l = length(d);
			if (l < best && l > 1e-4) {
				best = l;
				flow = d / l;
			}
		}
	}
	return flow;
}
// The splat field sampled with the flight squeezed out of it (features nearly twice as long along it) and the
// vertical grain.
float vmud_streaked(vec3 p_p, vec3 p_flow, float p_fw) {
	vec3 q = p_p - p_flow * (0.45 * dot(p_p, p_flow));
	return vmud_splat(q, p_fw) + 0.15 * (vmud_noise(vec3(p_p.x * 45.0, p_p.y * 5.0, p_p.z * 45.0) + 3.0) - 0.5);
}
)";
	code += R"(// The clods stuck to this vehicle (mud stage 4b): its row of PhysXVehicle3D's splat texture, two texels a clod.
float vmud_splats_level(vec3 p_p, vec4 p_splat) {
	float lvl = 0.0;
	int row = int(p_splat.x);
	int n = int(p_splat.y);
	for (int k = 0; k < n; k++) {
		lvl = vmud_join(lvl, vmud_splat_one(p_p, texelFetch(vehicle_mud_splats, ivec2(2 * k, row), 0), texelFetch(vehicle_mud_splats, ivec2(2 * k + 1, row), 0)));
	}
	return lvl;
}
)";
	code += R"(// Every region's level and the stuck clods'.
float vmud_all(vec3 p_p, vec4 p_w0, vec4 p_w1, vec4 p_w2, vec4 p_w3, vec4 p_fill, vec4 p_spray, vec4 p_body, vec4 p_splat) {
	float lvl = vmud_level(p_p, p_w0, p_w1, p_w2, p_w3, p_fill, p_spray, p_body);
	if (p_splat.y > 0.0) {
		lvl = max(lvl, vmud_splats_level(p_p, p_splat));
	}
	return lvl;
}
// The mud at world point p_world on a vehicle (p_frame0..2: world to vehicle rows; p_splat: its row of stuck clods
// and their count, see vmud_splats_level()): (cover, relief gradient in world space (x, y, z) per m). The cover's edge
// is filtered over the footprint p_fw; the gradient fades out over a footprint too wide to hold the lumps.
vec4 vmud_at(vec3 p_world, float p_fw, vec4 p_frame0, vec4 p_frame1, vec4 p_frame2, vec4 p_w0, vec4 p_w1, vec4 p_w2, vec4 p_w3, vec4 p_fill, vec4 p_spray, vec4 p_body, vec4 p_splat, out vec2 r_tone) {
	r_tone = vec2(1.0, 0.0);
	bool legs = p_body.w > 0.5;
	if (legs) {
		// Legs (mud stage 4e): p_w0/p_w1 the left sole and knee (w: its mud line, its flecks), p_w2/p_w3 the right,
		// p_frame0.xyz the way the character faces, p_fill.x the shin radius. The nearer leg's own frame: along the
		// shin, across it, towards the toe, so the mud moves with the bones through the stride.
		bool left = vmud_seg(p_world, p_w0.xyz, p_w1.xyz) <= vmud_seg(p_world, p_w2.xyz, p_w3.xyz);
		vec4 sole = left ? p_w0 : p_w2;
		vec4 knee = left ? p_w1 : p_w3;
		vec3 ax = knee.xyz - sole.xyz;
		float len = length(ax);
		ax = len > 1e-4 ? ax / len : vec3(0.0, 1.0, 0.0);
		vec3 across = cross(ax, p_frame0.xyz);
		across = dot(across, across) > 1e-6 ? normalize(across) : normalize(cross(ax, abs(ax.x) < 0.9 ? vec3(1.0, 0.0, 0.0) : vec3(0.0, 0.0, 1.0)));
		vec3 front = cross(across, ax);
		p_fill = vec4(sole.w, len, p_fill.x, knee.w);
		p_frame0 = vec4(across, -dot(across, sole.xyz));
		p_frame1 = vec4(ax, -dot(ax, sole.xyz));
		p_frame2 = vec4(front, -dot(front, sole.xyz));
		p_splat = vec4(0.0);
	}
	vec3 p = vec3(dot(p_frame0.xyz, p_world) + p_frame0.w, dot(p_frame1.xyz, p_world) + p_frame1.w, dot(p_frame2.xyz, p_world) + p_frame2.w);
	float lvl = vmud_all(p, p_w0, p_w1, p_w2, p_w3, p_fill, p_spray, p_body, p_splat);
	if (lvl <= 0.0) {
		return vec4(0.0);
	}
	float fw = max(p_fw, 1e-4);
	// The differences' step follows the footprint, fine enough near to hold the grit.
	float e = clamp(1.5 * fw, 0.0008, 0.003);
	vec3 flow = legs ? vec3(0.0, -1.0, 0.0) : vmud_flow(p, p_w0, p_w1, p_w2, p_w3);
	float s = vmud_streaked(p, flow, fw);
	float f = s + 1.2 * lvl;
	vec3 px = p + vec3(e, 0.0, 0.0);
	vec3 py = p + vec3(0.0, e, 0.0);
	vec3 pz = p + vec3(0.0, 0.0, e);
	vec3 ls = vec3(vmud_all(px, p_w0, p_w1, p_w2, p_w3, p_fill, p_spray, p_body, p_splat), vmud_all(py, p_w0, p_w1, p_w2, p_w3, p_fill, p_spray, p_body, p_splat),
			vmud_all(pz, p_w0, p_w1, p_w2, p_w3, p_fill, p_spray, p_body, p_splat));
	vec3 ss = vec3(vmud_streaked(px, flow, fw), vmud_streaked(py, flow, fw), vmud_streaked(pz, flow, fw));
	vec3 fs = ss + 1.2 * ls;
	// The edge's ramp: as wide as the field changes over one and a half footprints, and no softer: clay is there or
	// not, so where the field rises slowly its edge stays crisp rather than fading over centimetres.
	float w = max(0.03, 1.5 * length(fs - f) / e * fw);
	float c = vmud_cover_f(f, w);
	if (c <= 0.0) {
		return vec4(0.0);
	}
	float h0 = vmud_height(f, w, lvl, s, p, fw);
	vec3 hs = vec3(vmud_height(fs.x, w, ls.x, ss.x, px, fw), vmud_height(fs.y, w, ls.y, ss.y, py, fw), vmud_height(fs.z, w, ls.z, ss.z, pz, fw));
	// Drying cracks (round 11): the cake's dryness here, its thick middle drying last (as vmud_apply() tones it).
	float t0 = smoothstep(0.85, 1.2, lvl);
	float dry = 1.0 - clamp(p_body.z + 0.6 * t0 * (1.0 - p_body.z) + 0.25 * t0, 0.0, 1.0);
	if (dry > 0.45 && !legs) {
		vec3 ts = smoothstep(vec3(0.85), vec3(1.2), ls);
		vec3 drys = 1.0 - clamp(p_body.z + 0.6 * ts * (1.0 - p_body.z) + 0.25 * ts, 0.0, 1.0);
		vec2 k0 = vmud_crack(p, h0, dry, fw);
		vec2 kx = vmud_crack(px, hs.x, drys.x, fw);
		vec2 ky = vmud_crack(py, hs.y, drys.y, fw);
		vec2 kz = vmud_crack(pz, hs.z, drys.z, fw);
		h0 = (h0 + k0.y) * (1.0 - k0.x);
		hs = (hs + vec3(kx.y, ky.y, kz.y)) * (1.0 - vec3(kx.x, ky.x, kz.x));
		// The panel shows in the crack.
		c *= 1.0 - k0.x;
	}
	vec3 g = hs - h0;
	g *= (1.0 - smoothstep(0.004, 0.02, fw)) / e;
	// Back to world space: the frame's rows are a rotation.
	vec3 gw = g.x * p_frame0.xyz + g.y * p_frame1.xyz + g.z * p_frame2.xyz;
	// The tone: clay mottled over a few cm (more or less silt and organic matter) with a speckle of grit, and the
	// thick middle of a cake still wet (darker, glossier) after its thin edges have dried.
	float mottle = vmud_noise(p * 9.0 + 53.0);
	float speck = (vmud_noise(p * 260.0 + 11.0) - 0.5) * (1.0 - smoothstep(0.0015, 0.006, fw));
	r_tone = vec2(0.78 + 0.45 * mottle + 0.35 * speck, smoothstep(0.85, 1.2, lvl));
	return vec4(c, gw);
}
// Wet clay dark and glossy, drying to a pale matte crust (the crack crust's tone).
void vmud_apply(float p_cover, vec2 p_tone, vec3 p_color, float p_wet, inout vec3 r_albedo, inout float r_roughness, inout float r_metallic, inout float r_specular) {
	// The thick middle stays wet longer: it dries last.
	float wet = clamp(p_wet + 0.6 * p_tone.y * (1.0 - p_wet) + 0.25 * p_tone.y, 0.0, 1.0);
	vec3 dry = p_color * 1.6;
	dry = mix(dry, vec3(dot(dry, vec3(0.299, 0.587, 0.114))), 0.2);
	vec3 clay = mix(dry, p_color * 0.5, wet) * p_tone.x * mix(1.0, 0.62, p_tone.y * wet);
	// Patches richer in iron oxide read warmer, siltier ones greyer.
	clay *= mix(vec3(0.93, 0.97, 1.06), vec3(1.07, 0.99, 0.9), clamp((p_tone.x - 0.75) / 0.5, 0.0, 1.0));
	r_albedo = mix(r_albedo, clay, p_cover);
	// Wet clay glistens, but not as plastic: grit breaks its film up.
	r_roughness = mix(r_roughness, clamp(mix(0.95, 0.36, wet) + 0.35 * abs(1.0 - p_tone.x), 0.2, 1.0), p_cover);
	r_metallic = mix(r_metallic, 0.0, p_cover);
	r_specular = mix(r_specular, 0.5, p_cover);
}
)";
	return code;
}

void BaseMaterial3D::_update_shader() {
	if (!_is_initialized()) {
		_mark_ready();
	}

	MaterialKey mk = _compute_key();
	if (mk == current_key) {
		return; //no update required in the end
	}

	{
		// State compiled into the generated code below, which the path tracer's fixed-function hit group never runs.
		RTBaseMaterialState rt;
		rt.uv1_triplanar = flags[FLAG_UV1_USE_TRIPLANAR];
		rt.uv1_world_triplanar = flags[FLAG_UV1_USE_WORLD_TRIPLANAR];
		rt.uv2_triplanar = flags[FLAG_UV2_USE_TRIPLANAR];
		rt.uv2_world_triplanar = flags[FLAG_UV2_USE_WORLD_TRIPLANAR];
		rt.uv2_vertex_transform = detail_uv == DETAIL_UV_2 && !flags[FLAG_UV2_USE_TRIPLANAR];
		rt.proximity_fade = proximity_fade_enabled;
		rt.distance_fade_mode = distance_fade;
		rt.emission = features[FEATURE_EMISSION];
		rt.emission_add = emission_op == EMISSION_OP_ADD;
		rt.emission_on_uv2 = flags[FLAG_EMISSION_ON_UV2];
		rt.orm = orm;
		rt.ambient_occlusion = features[FEATURE_AMBIENT_OCCLUSION];
		rt.roughness_texture_channel = roughness_texture_channel;
		rt.texture_filter = texture_filter;
		rt.clearcoat = features[FEATURE_CLEARCOAT];
		rt.backlight = features[FEATURE_BACKLIGHT];
		rt.transmission = features[FEATURE_TRANSMISSION];
		rt.refraction = features[FEATURE_REFRACTION];
		rt.transmission_volume = features[FEATURE_TRANSMISSION] && !transmission_thin_walled;
		rt.subsurface_scattering = features[FEATURE_SUBSURFACE_SCATTERING];
		rt.subsurface_skin = features[FEATURE_SUBSURFACE_SCATTERING] && flags[FLAG_SUBSURFACE_MODE_SKIN];
		rt.hair = features[FEATURE_HAIR];
		rt.hair_melanin = hair_color_mode == HAIR_COLOR_MELANIN;
		rt.hair_direction = hair_direction;
		rt.hair_cards = hair_cards;
		rt.wetness = features[FEATURE_WETNESS];
		rt.wetness_from_weather = wetness_from_weather;
		rt.wetness_canopy = features[FEATURE_WETNESS] && wetness_from_weather && wetness_canopy;
		rt.wetness_moving = features[FEATURE_WETNESS] && wetness_from_weather && !wetness_canopy && wetness_moving;
		rt.wetness_standing_water = features[FEATURE_WETNESS] && wetness_from_weather && !wetness_canopy && wetness_standing_water;
		rt.wetness_body = features[FEATURE_WETNESS] && wetness_body;
		rt.albedo_from_vertex_color = flags[FLAG_ALBEDO_FROM_VERTEX_COLOR];
		rt.vertex_color_srgb = flags[FLAG_SRGB_VERTEX_COLOR];
		rt.glaze = glaze;
		rt.snow = features[FEATURE_SNOW];
		rt.snow_from_weather = snow_from_weather;
		rt.snow_on_body = features[FEATURE_SNOW] && snow_on_body;
		rt.ground_deform_patch = features[FEATURE_GROUND_DEFORM] && ground_deform_patch;
		rt.ground_deform_terrain = features[FEATURE_GROUND_DEFORM] && !ground_deform_patch;
		rt.mud = features[FEATURE_MUD];
		rt.ground_mud_clod = ground_mud_clod;
		rt.normal_map = features[FEATURE_NORMAL_MAPPING];
		_material_set_param(shader_names->rt_base_material_state, rt.encode());
	}

	{
		MutexLock lock(shader_map_mutex);
		ShaderData *v = shader_map.getptr(current_key);
		if (v) {
			v->users--;
			if (v->users == 0) {
				// Deallocate shader which is no longer in use.
				shader_rid = RID();
				RS::get_singleton()->free_rid(v->shader);
				shader_map.erase(current_key);
			}
		}

		current_key = mk;

		v = shader_map.getptr(mk);
		if (v) {
			shader_rid = v->shader;
			v->users++;

			if (_get_material().is_valid()) {
				RS::get_singleton()->material_set_shader(_get_material(), shader_rid);
			}

			return;
		}
	}

	// From this point, it is possible that multiple threads requesting the same key will
	// race to create the shader. The winner, which is the one found in shader_map, will be
	// used. The losers will free their shader.

	String texfilter_str;
	// Force linear filtering for the heightmap texture, as the heightmap effect
	// looks broken with nearest-neighbor filtering (with and without Deep Parallax).
	String texfilter_height_str;
	switch (texture_filter) {
		case TEXTURE_FILTER_NEAREST:
			texfilter_str = "filter_nearest";
			texfilter_height_str = "filter_linear";
			break;
		case TEXTURE_FILTER_LINEAR:
			texfilter_str = "filter_linear";
			texfilter_height_str = "filter_linear";
			break;
		case TEXTURE_FILTER_NEAREST_WITH_MIPMAPS:
			texfilter_str = "filter_nearest_mipmap";
			texfilter_height_str = "filter_linear_mipmap";
			break;
		case TEXTURE_FILTER_LINEAR_WITH_MIPMAPS:
			texfilter_str = "filter_linear_mipmap";
			texfilter_height_str = "filter_linear_mipmap";
			break;
		case TEXTURE_FILTER_NEAREST_WITH_MIPMAPS_ANISOTROPIC:
			texfilter_str = "filter_nearest_mipmap_anisotropic";
			texfilter_height_str = "filter_linear_mipmap_anisotropic";
			break;
		case TEXTURE_FILTER_LINEAR_WITH_MIPMAPS_ANISOTROPIC:
			texfilter_str = "filter_linear_mipmap_anisotropic";
			texfilter_height_str = "filter_linear_mipmap_anisotropic";
			break;
		case TEXTURE_FILTER_MAX:
			break; // Internal value, skip.
	}

	if (flags[FLAG_USE_TEXTURE_REPEAT]) {
		texfilter_str += ", repeat_enable";
		texfilter_height_str += ", repeat_enable";
	} else {
		texfilter_str += ", repeat_disable";
		texfilter_height_str += ", repeat_disable";
	}

	// Add a comment to describe the shader origin (useful when converting to ShaderMaterial).
	String code = vformat(
			"// NOTE: Shader automatically converted from " GODOT_VERSION_NAME " " GODOT_VERSION_FULL_CONFIG "'s %s.\n\n",
			orm ? "ORMMaterial3D" : "StandardMaterial3D");

	// Define shader type and render mode based on property values.
	code += "shader_type spatial;\nrender_mode ";
	switch (blend_mode) {
		case BLEND_MODE_MIX:
			code += "blend_mix";
			break;
		case BLEND_MODE_ADD:
			code += "blend_add";
			break;
		case BLEND_MODE_SUB:
			code += "blend_sub";
			break;
		case BLEND_MODE_MUL:
			code += "blend_mul";
			break;
		case BLEND_MODE_PREMULT_ALPHA:
			code += "blend_premul_alpha";
			break;
		case BLEND_MODE_OIT:
			code += "blend_oit";
			break;
		case BLEND_MODE_MAX:
			break; // Internal value, skip.
	}

	DepthDrawMode ddm = depth_draw_mode;
	if (features[FEATURE_REFRACTION] || features[FEATURE_TRANSMISSION]) {
		ddm = DEPTH_DRAW_ALWAYS;
	}

	switch (ddm) {
		case DEPTH_DRAW_OPAQUE_ONLY:
			code += ", depth_draw_opaque";
			break;
		case DEPTH_DRAW_ALWAYS:
			code += ", depth_draw_always";
			break;
		case DEPTH_DRAW_DISABLED:
			code += ", depth_draw_never";
			break;
		case DEPTH_DRAW_MAX:
			break; // Internal value, skip.
	}

	switch (cull_mode) {
		case CULL_BACK:
			code += ", cull_back";
			break;
		case CULL_FRONT:
			code += ", cull_front";
			break;
		case CULL_DISABLED:
			code += ", cull_disabled";
			break;
		case CULL_MAX:
			break; // Internal value, skip.
	}
	switch (diffuse_mode) {
		case DIFFUSE_BURLEY:
			code += ", diffuse_burley";
			break;
		case DIFFUSE_LAMBERT:
			code += ", diffuse_lambert";
			break;
		case DIFFUSE_LAMBERT_WRAP:
			code += ", diffuse_lambert_wrap";
			break;
		case DIFFUSE_TOON:
			code += ", diffuse_toon";
			break;
		case DIFFUSE_MAX:
			break; // Internal value, skip.
	}
	switch (specular_mode) {
		case SPECULAR_SCHLICK_GGX:
			code += ", specular_schlick_ggx";
			break;
		case SPECULAR_TOON:
			code += ", specular_toon";
			break;
		case SPECULAR_DISABLED:
			code += ", specular_disabled";
			break;
		case SPECULAR_MAX:
			break; // Internal value, skip.
	}
	if (features[FEATURE_SUBSURFACE_SCATTERING] && flags[FLAG_SUBSURFACE_MODE_SKIN]) {
		code += ", sss_mode_skin";
	}

	if (shading_mode == SHADING_MODE_UNSHADED) {
		code += ", unshaded";
	}
	switch (billboard_mode) {
		case BILLBOARD_ENABLED:
			code += ", billboard";
			break;
		case BILLBOARD_FIXED_Y:
			code += ", billboard_y";
			break;
		case BILLBOARD_PARTICLES:
			code += ", billboard_particles";
			break;
		case BILLBOARD_DISABLED:
		case BILLBOARD_MAX:
			break;
	}
	if (billboard_mode != BILLBOARD_DISABLED && flags[FLAG_BILLBOARD_KEEP_SCALE]) {
		code += ", billboard_keep_scale";
	}
	if (flags[FLAG_FIXED_SIZE]) {
		code += ", fixed_size";
	}
	if (flags[FLAG_DISABLE_DEPTH_TEST]) {
		code += ", depth_test_disabled";
	} else {
		switch (depth_test) {
			case DEPTH_TEST_DEFAULT:
				// depth_test_default is the default behavior, no need to emit it here.
				break;
			case DEPTH_TEST_INVERTED:
				code += ", depth_test_inverted";
				break;
			case DEPTH_TEST_MAX:
				break; // Internal value, skip.
		}
	}
	if (flags[FLAG_PARTICLE_TRAILS_MODE]) {
		code += ", particle_trails";
	}
	if (shading_mode == SHADING_MODE_PER_VERTEX) {
		code += ", vertex_lighting";
	}
	if (flags[FLAG_DONT_RECEIVE_SHADOWS]) {
		code += ", shadows_disabled";
	}
	if (flags[FLAG_DISABLE_AMBIENT_LIGHT]) {
		code += ", ambient_light_disabled";
	}
	if (flags[FLAG_USE_SHADOW_TO_OPACITY]) {
		code += ", shadow_to_opacity";
	}
	if (flags[FLAG_DISABLE_FOG]) {
		code += ", fog_disabled";
	}
	if (flags[FLAG_DISABLE_SPECULAR_OCCLUSION]) {
		code += ", specular_occlusion_disabled";
	}
	if (transparency == TRANSPARENCY_ALPHA_DEPTH_PRE_PASS) {
		code += ", depth_prepass_alpha";
	}
	// (What the render mode takes: a blended surface that writes no depth or stencil.)
	const bool blended = blend_mode == BLEND_MODE_ADD ? transparency == TRANSPARENCY_DISABLED || transparency == TRANSPARENCY_ALPHA : transparency == TRANSPARENCY_ALPHA && (blend_mode == BLEND_MODE_MIX || blend_mode == BLEND_MODE_PREMULT_ALPHA);
	if (flags[FLAG_HALF_RESOLUTION] && blended && depth_draw_mode != DEPTH_DRAW_ALWAYS && stencil_mode == STENCIL_MODE_DISABLED && !flags[FLAG_USE_POINT_SIZE]) {
		code += ", half_resolution";
	}

	// Although it's technically possible to do alpha antialiasing without using alpha hash or alpha scissor,
	// it is restricted in the base material because it has no use, and abusing it with regular Alpha blending can
	// saturate the MSAA mask.
	if (transparency == TRANSPARENCY_ALPHA_HASH || transparency == TRANSPARENCY_ALPHA_SCISSOR) {
		// Alpha antialiasing is only useful with ALPHA_HASH or ALPHA_SCISSOR.
		if (alpha_antialiasing_mode == ALPHA_ANTIALIASING_ALPHA_TO_COVERAGE) {
			code += ", alpha_to_coverage";
		} else if (alpha_antialiasing_mode == ALPHA_ANTIALIASING_ALPHA_TO_COVERAGE_AND_TO_ONE) {
			code += ", alpha_to_coverage_and_one";
		}
	}
	if (features[FEATURE_TRANSMISSION] || features[FEATURE_REFRACTION]) {
		// The path tracer traces the light through these surfaces itself (it has no screen to read),
		// so it hits them as opaque surfaces rather than alpha-blending them.
		code += ", rt_force_opaque";
	}

	code += ";\n";

	if (stencil_mode != STENCIL_MODE_DISABLED && stencil_flags != 0) {
		code += "stencil_mode ";

		if (stencil_flags & STENCIL_FLAG_READ) {
			code += "read";
		}

		if (stencil_flags & STENCIL_FLAG_WRITE) {
			if (stencil_flags & STENCIL_FLAG_READ) {
				code += ", ";
			}
			code += "write";
		}

		if (stencil_flags & STENCIL_FLAG_WRITE_DEPTH_FAIL) {
			if (stencil_flags & (STENCIL_FLAG_READ | STENCIL_FLAG_WRITE)) {
				code += ", ";
			}
			code += "write_depth_fail";
		}

		switch (stencil_compare) {
			case STENCIL_COMPARE_ALWAYS:
				code += ", compare_always";
				break;
			case STENCIL_COMPARE_LESS:
				code += ", compare_less";
				break;
			case STENCIL_COMPARE_EQUAL:
				code += ", compare_equal";
				break;
			case STENCIL_COMPARE_LESS_OR_EQUAL:
				code += ", compare_less_or_equal";
				break;
			case STENCIL_COMPARE_GREATER:
				code += ", compare_greater";
				break;
			case STENCIL_COMPARE_NOT_EQUAL:
				code += ", compare_not_equal";
				break;
			case STENCIL_COMPARE_GREATER_OR_EQUAL:
				code += ", compare_greater_or_equal";
				break;
			case STENCIL_COMPARE_MAX:
				break;
		}

		code += vformat(", %s;\n", stencil_reference);
	}

	// Generate list of uniforms.
	code += vformat(R"(
uniform vec4 albedo : source_color;
uniform sampler2D texture_albedo : source_color, %s;
)",
			texfilter_str);

	if (grow_enabled) {
		code += "uniform float grow : hint_range(-16.0, 16.0, 0.001);\n";
	}

	if (proximity_fade_enabled) {
		code += "uniform float proximity_fade_distance : hint_range(0.0, 4096.0, 0.01);\n";
	}
	if (distance_fade != DISTANCE_FADE_DISABLED) {
		code += R"(
uniform float distance_fade_min : hint_range(0.0, 4096.0, 0.01);
uniform float distance_fade_max : hint_range(0.0, 4096.0, 0.01);
)";
	}

	if (flags[FLAG_ALBEDO_TEXTURE_MSDF] && flags[FLAG_UV1_USE_TRIPLANAR]) {
		String msg = "MSDF is not supported on triplanar materials. Ignoring MSDF in favor of triplanar mapping.";
		if (textures[TEXTURE_ALBEDO].is_valid()) {
			WARN_PRINT(vformat("%s (albedo %s): " + msg, get_path(), textures[TEXTURE_ALBEDO]->get_path()));
		} else if (!get_path().is_empty()) {
			WARN_PRINT(vformat("%s: " + msg, get_path()));
		} else {
			WARN_PRINT(msg);
		}
	}

	if (flags[FLAG_ALBEDO_TEXTURE_MSDF] && !flags[FLAG_UV1_USE_TRIPLANAR]) {
		code += R"(
uniform float msdf_pixel_range : hint_range(1.0, 100.0, 1.0);
uniform float msdf_outline_size : hint_range(0.0, 250.0, 1.0);
)";
	}

	// Alpha scissor is only valid if there is no antialiasing edge.
	// Alpha hash is valid whenever, but not with alpha scissor.
	if (transparency == TRANSPARENCY_ALPHA_SCISSOR) {
		code += "uniform float alpha_scissor_threshold : hint_range(0.0, 1.0, 0.001);\n";
	} else if (transparency == TRANSPARENCY_ALPHA_HASH) {
		code += "uniform float alpha_hash_scale : hint_range(0.0, 2.0, 0.01);\n";
	}
	// If alpha antialiasing isn't off, add in the edge variable.
	if (alpha_antialiasing_mode != ALPHA_ANTIALIASING_OFF &&
			(transparency == TRANSPARENCY_ALPHA_SCISSOR || transparency == TRANSPARENCY_ALPHA_HASH)) {
		code += "uniform float alpha_antialiasing_edge : hint_range(0.0, 1.0, 0.01);\n";
	}

	code += "uniform ivec2 albedo_texture_size;\n";
	code += "uniform float point_size : hint_range(0.1, 128.0, 0.1);\n";

	if (!orm) {
		code += vformat(R"(
uniform float roughness : hint_range(0.0, 1.0);
uniform sampler2D texture_metallic : hint_default_white, %s;
uniform vec4 metallic_texture_channel;
)",
				texfilter_str);
		switch (roughness_texture_channel) {
			case TEXTURE_CHANNEL_RED: {
				code += vformat("uniform sampler2D texture_roughness : hint_roughness_r, %s;\n", texfilter_str);
			} break;
			case TEXTURE_CHANNEL_GREEN: {
				code += vformat("uniform sampler2D texture_roughness : hint_roughness_g, %s;\n", texfilter_str);
			} break;
			case TEXTURE_CHANNEL_BLUE: {
				code += vformat("uniform sampler2D texture_roughness : hint_roughness_b, %s;\n", texfilter_str);
			} break;
			case TEXTURE_CHANNEL_ALPHA: {
				code += vformat("uniform sampler2D texture_roughness : hint_roughness_a, %s;\n", texfilter_str);
			} break;
			case TEXTURE_CHANNEL_GRAYSCALE: {
				code += vformat("uniform sampler2D texture_roughness : hint_roughness_gray, %s;\n", texfilter_str);
			} break;
			case TEXTURE_CHANNEL_MAX:
				break; // Internal value, skip.
		}

		code += R"(
uniform float specular : hint_range(0.0, 1.0, 0.01);
uniform float metallic : hint_range(0.0, 1.0, 0.01);
)";
	} else {
		code += "uniform sampler2D texture_orm : hint_roughness_g, " + texfilter_str + ";\n";
	}

	if (billboard_mode == BILLBOARD_PARTICLES) {
		code += R"(
uniform int particles_anim_h_frames : hint_range(1, 128);
uniform int particles_anim_v_frames : hint_range(1, 128);
uniform bool particles_anim_loop;
)";
	}

	if (features[FEATURE_EMISSION]) {
		code += vformat(R"(
uniform sampler2D texture_emission : source_color, hint_default_black, %s;
uniform vec4 emission : source_color;
uniform float emission_energy : hint_range(0.0, 100.0, 0.01);
uniform float emission_indirect_energy : hint_range(0.0, 100.0, 0.01);
)",
				texfilter_str);
	}

	if (features[FEATURE_REFRACTION]) {
		code += vformat(R"(
uniform sampler2D texture_refraction : %s;
uniform float refraction : hint_range(-1.0, 1.0, 0.001);
uniform vec4 refraction_texture_channel;
)",
				texfilter_str);
	}

	if (features[FEATURE_TRANSMISSION]) {
		code += vformat(R"(
uniform float transmission : hint_range(0.0, 1.0, 0.01);
uniform sampler2D texture_transmission : hint_default_white, %s;
uniform float transmission_ior : hint_range(1.0, 3.0, 0.01);
uniform vec4 transmission_attenuation_color : source_color;
uniform float transmission_attenuation_distance : hint_range(0.0, 1000.0, 0.01);
uniform float transmission_thickness : hint_range(0.0, 100.0, 0.001);
uniform float transmission_scatter_strength : hint_range(0.0, 1.0, 0.01);
uniform vec4 transmission_scatter_color : source_color;
uniform float transmission_scatter_anisotropy : hint_range(-0.99, 0.99, 0.01);
)",
				texfilter_str);
	}

	if (features[FEATURE_HAIR]) {
		code += vformat(R"(
uniform float hair_melanin : hint_range(0.0, 1.0, 0.01);
uniform float hair_melanin_redness : hint_range(0.0, 1.0, 0.01);
uniform float hair_roughness : hint_range(0.0, 1.0, 0.01);
uniform float hair_radial_roughness : hint_range(0.0, 1.0, 0.01);
uniform float hair_cuticle_tilt : hint_range(-10.0, 10.0, 0.1);
uniform vec3 hair_crown;
uniform sampler2D texture_hair_mask : hint_default_white, %s;
uniform vec4 hair_mask_texture_channel;
varying vec2 hair_flow;
)",
				texfilter_str);
	}

	if (features[FEATURE_WETNESS]) {
		code += R"(
uniform float wetness_porosity : hint_range(0.0, 1.0, 0.01);
uniform float wetness_amount : hint_range(0.0, 1.0, 0.01);
)";
		if (wetness_from_weather && !wetness_canopy && wetness_standing_water) {
			code += "uniform float wetness_standing_relief : hint_range(0.0, 50.0, 0.1);\n";
		}
		code += get_wetness_functions_code(wetness_from_weather);
	}

	if (features[FEATURE_SNOW]) {
		code += R"(
uniform float snow_amount : hint_range(0.0, 1.0, 0.01);
uniform float snow_max_slope : hint_range(0.0, 90.0, 0.1);
)";
		code += get_snow_functions_code(snow_from_weather);
		if (snow_on_body) {
			// The snow a moving body carries (SnowBodies, docs/ideas/snow.md follow-up 18): depth m, albedo, melt water,
			// 1 + density / 1000 (0: not tracked). Slot 12, after the mud slots; the path tracer reads the same slot.
			code += "instance uniform vec4 snow_body : instance_index(12);\n";
		}
	}

	if (features[FEATURE_MUD]) {
		code += get_mud_functions_code();
	}

	if (features[FEATURE_REFRACTION] || features[FEATURE_TRANSMISSION]) {
		code += "uniform sampler2D screen_texture : hint_screen_texture, repeat_disable, filter_linear_mipmap;\n";
	}

	if (features[FEATURE_REFRACTION] || (features[FEATURE_TRANSMISSION] && !transmission_thin_walled)) {
		code += "uniform sampler2D depth_texture : hint_depth_texture, repeat_disable, filter_nearest;\n";
	}

	if (features[FEATURE_NORMAL_MAPPING]) {
		code += vformat(R"(
uniform sampler2D texture_normal : hint_roughness_normal, %s;
uniform float normal_scale : hint_range(-16.0, 16.0);
)",
				texfilter_str);
	}
	if (features[FEATURE_BENT_NORMAL_MAPPING]) {
		code += vformat(R"(
uniform sampler2D texture_bent_normal : hint_roughness_normal, %s;
)",
				texfilter_str);
	}
	if (features[FEATURE_RIM]) {
		code += vformat(R"(
uniform float rim : hint_range(0.0, 1.0, 0.01);
uniform float rim_tint : hint_range(0.0, 1.0, 0.01);
uniform sampler2D texture_rim : hint_default_white, %s;
)",
				texfilter_str);
	}
	if (features[FEATURE_CLEARCOAT]) {
		code += vformat(R"(
uniform float clearcoat : hint_range(0.0, 1.0, 0.01);
uniform float clearcoat_roughness : hint_range(0.0, 1.0, 0.01);
uniform sampler2D texture_clearcoat : hint_default_white, %s;
)",
				texfilter_str);
	}
	if (features[FEATURE_ANISOTROPY]) {
		code += vformat(R"(
uniform float anisotropy_ratio : hint_range(0.0, 1.0, 0.01);
uniform sampler2D texture_flowmap : hint_anisotropy, %s;
)",
				texfilter_str);
	}
	if (features[FEATURE_AMBIENT_OCCLUSION]) {
		code += vformat(R"(
uniform sampler2D texture_ambient_occlusion : hint_default_white, %s;
uniform vec4 ao_texture_channel;
uniform float ao_light_affect : hint_range(0.0, 1.0, 0.01);
)",
				texfilter_str);
	}

	if (features[FEATURE_DETAIL]) {
		code += vformat(R"(
uniform sampler2D texture_detail_albedo : source_color, %s;
uniform sampler2D texture_detail_normal : hint_normal, %s;
uniform sampler2D texture_detail_mask : hint_default_white, %s;
)",
				texfilter_str, texfilter_str, texfilter_str);
	}

	if (features[FEATURE_SUBSURFACE_SCATTERING]) {
		code += vformat(R"(
uniform float subsurface_scattering_strength : hint_range(0.0, 1.0, 0.01);
uniform sampler2D texture_subsurface_scattering : hint_default_white, %s;
)",
				texfilter_str);
	}

	if (features[FEATURE_SUBSURFACE_TRANSMITTANCE]) {
		code += vformat(R"(
uniform vec4 transmittance_color : source_color;
uniform float transmittance_depth : hint_range(0.001, 8.0, 0.001);
uniform sampler2D texture_subsurface_transmittance : hint_default_white, %s;
uniform float transmittance_boost : hint_range(0.0, 1.0, 0.01);
)",
				texfilter_str);
	}

	if (features[FEATURE_BACKLIGHT]) {
		code += vformat(R"(
uniform vec4 backlight : source_color;
uniform sampler2D texture_backlight : hint_default_black, %s;
)",
				texfilter_str);
	}

	if (features[FEATURE_HEIGHT_MAPPING]) {
		code += vformat(R"(
uniform sampler2D texture_heightmap : hint_default_black, %s;
uniform float heightmap_scale : hint_range(-16.0, 16.0, 0.001);
uniform int heightmap_min_layers : hint_range(1, 64);
uniform int heightmap_max_layers : hint_range(1, 64);
uniform vec2 heightmap_flip;
)",
				texfilter_height_str);
	}
	if (flags[FLAG_UV1_USE_TRIPLANAR]) {
		code += "varying vec3 uv1_triplanar_pos;\n";
	}
	if (flags[FLAG_UV2_USE_TRIPLANAR]) {
		code += "varying vec3 uv2_triplanar_pos;\n";
	}
	if (flags[FLAG_UV1_USE_TRIPLANAR]) {
		code += R"(
uniform float uv1_blend_sharpness : hint_range(0.0, 150.0, 0.001);
varying vec3 uv1_power_normal;
)";
	}

	if (flags[FLAG_UV2_USE_TRIPLANAR]) {
		code += R"(uniform float uv2_blend_sharpness : hint_range(0.0, 150.0, 0.001);
varying vec3 uv2_power_normal;
)";
	}

	code += R"(
uniform vec3 uv1_scale;
uniform vec3 uv1_offset;
uniform vec3 uv2_scale;
uniform vec3 uv2_offset;
)";

	if (flags[FLAG_USE_Z_CLIP_SCALE]) {
		code += "uniform float z_clip_scale : hint_range(0.01, 1.0, 0.01);\n";
	}

	if (features[FEATURE_GROUND_DEFORM]) {
		code += _ground_deform_code(false, ground_deform_patch);
	} else if (ground_mud_clod) {
		// A clod reads the patch's field and the mud scan at its own spot (its vertices stay as they are).
		code += _ground_deform_code(false, true);
	}
	// The rain's functions (raindrop rings on the patch's standing water, beads on a wet canopy), once.
	if ((features[FEATURE_GROUND_DEFORM] && ground_deform_patch) || (features[FEATURE_WETNESS] && (wetness_from_weather || wetness_body)) || glaze) {
		code += get_rain_functions_code(true);
	}
	if (features[FEATURE_WETNESS] && wetness_body) {
		// A body's own water (docs/ideas/wet-skin.md), per instance from PhysXSkinWetness3D: x the drops the rain left
		// (0..1), y the world height the body has been under water up to, z that band's water (0..1). The path tracer
		// reads the same slot.
		code += "instance uniform vec4 body_wet : instance_index(15);\n";
	}
	// The rain the face catches (walls run with it in streaks).
	const bool surface_rain = features[FEATURE_WETNESS] && wetness_from_weather && !wetness_canopy;
	if (surface_rain) {
		code += get_surface_rain_functions_code(true);
		if (wetness_moving) {
			// A moving surface's own velocity through the air (world m/s) and the share of its running water a wiper
			// cleared, per instance; the path tracer reads the same slots.
			code += "instance uniform vec3 rain_slipstream : instance_index(13);\n";
			code += "instance uniform float rain_wipe : instance_index(14);\n";
		}
	}
	if (glaze) {
		code += get_glaze_functions_code();
	}
	if (features[FEATURE_GROUND_DEFORM] && ground_deform_patch) {
		code += get_water_impact_functions_code();
	}

	if (flags[FLAG_USE_FOV_OVERRIDE]) {
		code += "uniform float fov_override : hint_range(1.0, 179.0, 0.1);\n";
	}

	// Generate vertex shader.
	code += R"(
void vertex() {)";

	if (features[FEATURE_GROUND_DEFORM]) {
		// First, so everything below (triplanar positions, world normals) sees the moved vertex.
		code += "\n	ground_deform_vertex(MODEL_MATRIX, VERTEX, NORMAL, TANGENT, BINORMAL);\n";
		if (ground_deform_patch) {
			// vertex() must read the serial for the path tracer to count the material's parameters among what its
			// capture depends on; declared and unread, bumping it recaptured nothing.
			code += "	VERTEX.y += 0.0 * ground_deform_serial;\n";
		}
	}

	if (flags[FLAG_SRGB_VERTEX_COLOR]) {
		code += R"(
	// Vertex Color is sRGB: Enabled
	if (!OUTPUT_IS_SRGB) {
		COLOR.rgb = mix(
				pow((COLOR.rgb + vec3(0.055)) * (1.0 / (1.0 + 0.055)), vec3(2.4)),
				COLOR.rgb * (1.0 / 12.92),
				lessThan(COLOR.rgb, vec3(0.04045)));
	}
)";
	}
	if (flags[FLAG_USE_POINT_SIZE]) {
		code += R"(
	// Use Point Size: Enabled
	POINT_SIZE = point_size;
)";
	}

	if (shading_mode == SHADING_MODE_PER_VERTEX) {
		code += R"(
	// Shading Mode: Per Vertex
	ROUGHNESS = roughness;
)";
	}

	if (!flags[FLAG_UV1_USE_TRIPLANAR]) {
		code += R"(
	UV = UV * uv1_scale.xy + uv1_offset.xy;
)";
	}

	if (detail_uv == DETAIL_UV_2 && !flags[FLAG_UV2_USE_TRIPLANAR]) {
		// Don't add a newline if the UV assignment above is already performed,
		// so that UV1 and UV2 are closer to each other.
		if (flags[FLAG_UV1_USE_TRIPLANAR]) {
			code += "\n";
		}
		code += R"(	// Detail UV Layer: UV2
	UV2 = UV2 * uv2_scale.xy + uv2_offset.xy;
)";
	}

	// The billboard and fixed_size transforms come from the render modes emitted above.
	if (billboard_mode == BILLBOARD_PARTICLES) {
		code += R"(
	// Billboard Mode: Particles (flipbook animation)
	float h_frames = float(particles_anim_h_frames);
	float v_frames = float(particles_anim_v_frames);
	float particle_total_frames = float(particles_anim_h_frames * particles_anim_v_frames);
	float particle_frame = floor(INSTANCE_CUSTOM.z * float(particle_total_frames));
	if (!particles_anim_loop) {
		particle_frame = clamp(particle_frame, 0.0, particle_total_frames - 1.0);
	} else {
		particle_frame = mod(particle_frame, particle_total_frames);
	}
	UV /= vec2(h_frames, v_frames);
	UV += vec2(mod(particle_frame, h_frames) / h_frames, floor((particle_frame + 0.5) / h_frames) / v_frames);
)";
	}

	if (flags[FLAG_UV1_USE_TRIPLANAR] || flags[FLAG_UV2_USE_TRIPLANAR]) {
		// Generate tangent and binormal in world space.
		if (flags[FLAG_UV1_USE_WORLD_TRIPLANAR]) {
			code += R"(
	vec3 normal = MODEL_NORMAL_MATRIX * NORMAL;
)";
		} else {
			code += R"(
	vec3 normal = NORMAL;
)";
		}
		code += R"(
	TANGENT = vec3(0.0, 0.0, -1.0) * abs(normal.x);
	TANGENT += vec3(1.0, 0.0, 0.0) * abs(normal.y);
	TANGENT += vec3(1.0, 0.0, 0.0) * abs(normal.z);
)";
		if (flags[FLAG_UV1_USE_WORLD_TRIPLANAR]) {
			code += "	TANGENT = inverse(MODEL_NORMAL_MATRIX) * normalize(TANGENT);\n";
		} else {
			code += "	TANGENT = normalize(TANGENT);\n";
		}

		code += R"(
	BINORMAL = vec3(0.0, 1.0, 0.0) * abs(normal.x);
	BINORMAL += vec3(0.0, 0.0, -1.0) * abs(normal.y);
	BINORMAL += vec3(0.0, 1.0, 0.0) * abs(normal.z);
)";
		if (flags[FLAG_UV1_USE_WORLD_TRIPLANAR]) {
			code += "	BINORMAL = inverse(MODEL_NORMAL_MATRIX) * normalize(BINORMAL);\n";
		} else {
			code += "	BINORMAL = normalize(BINORMAL);\n";
		}
	}

	if (flags[FLAG_UV1_USE_TRIPLANAR]) {
		if (flags[FLAG_UV1_USE_WORLD_TRIPLANAR]) {
			code += R"(
	// UV1 Triplanar: Enabled (with World Triplanar)
	uv1_power_normal = pow(abs(normal), vec3(uv1_blend_sharpness));
	uv1_triplanar_pos = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz * uv1_scale + uv1_offset;
)";
		} else {
			code += R"(
	// UV1 Triplanar: Enabled
	uv1_power_normal = pow(abs(NORMAL), vec3(uv1_blend_sharpness));
	uv1_triplanar_pos = VERTEX * uv1_scale + uv1_offset;
)";
		}
		code += R"(	uv1_power_normal /= dot(uv1_power_normal, vec3(1.0));
	uv1_triplanar_pos *= vec3(1.0, -1.0, 1.0);
)";
	}

	if (flags[FLAG_UV2_USE_TRIPLANAR]) {
		if (flags[FLAG_UV2_USE_WORLD_TRIPLANAR]) {
			code += R"(
	// UV2 Triplanar: Enabled (with World Triplanar)
	uv2_power_normal = pow(abs(mat3(MODEL_MATRIX) * NORMAL), vec3(uv2_blend_sharpness));
	uv2_triplanar_pos = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz * uv2_scale + uv2_offset;
)";
		} else {
			code += R"(
	// UV2 Triplanar: Enabled
	uv2_power_normal = pow(abs(NORMAL), vec3(uv2_blend_sharpness));
	uv2_triplanar_pos = VERTEX * uv2_scale + uv2_offset;
)";
		}
		code += R"(	uv2_power_normal /= dot(uv2_power_normal, vec3(1.0));
	uv2_triplanar_pos *= vec3(1.0, -1.0, 1.0);
)";
	}

	if (grow_enabled) {
		code += R"(
	// Grow: Enabled
	VERTEX += NORMAL * grow;
)";
	}

	if (flags[FLAG_USE_Z_CLIP_SCALE]) {
		code += R"(
	Z_CLIP_SCALE = z_clip_scale;
)";
	}

	if (flags[FLAG_USE_FOV_OVERRIDE]) {
		code += R"(
	if (!IN_SHADOW_PASS) {
		float flip_y = sign(PROJECTION_MATRIX[1][1]);
		float aspect = PROJECTION_MATRIX[1][1] / PROJECTION_MATRIX[0][0];
		float f = flip_y / tan(fov_override * PI / 360.0);
		PROJECTION_MATRIX[0][0] = f / aspect;
		PROJECTION_MATRIX[1][1] = f;
	}
)";
	}

	if (features[FEATURE_HAIR]) {
		// The strand direction in the mesh's tangent space, for the anisotropic highlight below.
		switch (hair_direction) {
			case HAIR_DIRECTION_CROWN: {
				code += R"(
	// Hair: strands run away from the crown along the surface.
	vec3 hair_dir = VERTEX - hair_crown;
	hair_dir -= dot(hair_dir, NORMAL) * NORMAL;
	hair_flow = vec2(dot(hair_dir, TANGENT), dot(hair_dir, BINORMAL));
)";
			} break;
			case HAIR_DIRECTION_TANGENT: {
				code += "	hair_flow = vec2(1.0, 0.0);\n";
			} break;
			default: {
				code += "	hair_flow = vec2(0.0, 1.0);\n";
			} break;
		}
	}

	// End of the vertex shader function.
	code += "}\n";

	if (flags[FLAG_ALBEDO_TEXTURE_MSDF] && !flags[FLAG_UV1_USE_TRIPLANAR]) {
		code += R"(
float msdf_median(float r, float g, float b) {
	return max(min(r, g), min(max(r, g), b));
}
)";
	}

	if (flags[FLAG_UV1_USE_TRIPLANAR] || flags[FLAG_UV2_USE_TRIPLANAR]) {
		code += R"(
vec4 triplanar_texture(sampler2D p_sampler, vec3 p_weights, vec3 p_triplanar_pos) {
	vec4 samp = vec4(0.0);
	samp += texture(p_sampler, p_triplanar_pos.xy) * p_weights.z;
	samp += texture(p_sampler, p_triplanar_pos.xz) * p_weights.y;
	samp += texture(p_sampler, p_triplanar_pos.zy * vec2(-1.0, 1.0)) * p_weights.x;
	return samp;
}
)";
	}

	if (camera_cutout) {
		code += get_camera_cutout_functions_code();
	}

	const bool lit_by_water = water_light && shading_mode != SHADING_MODE_UNSHADED;
	if (lit_by_water) {
		code += get_water_light_shader_code();
	}

	// Generate fragment shader.
	code += R"(
void fragment() {)";
	// The camera cut-out (camera_cutout global): first, so nothing else runs where the surface is cut. The path
	// tracer cuts the same materials: those whose code calls camera_cutout_discard().
	if (camera_cutout) {
		code += R"(
	if (!IN_SHADOW_PASS && camera_cutout.w > 0.0 && camera_cutout_discard((INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz, INV_VIEW_MATRIX, PROJECTION_MATRIX, FRAGCOORD.xy)) {
		discard;
	}
)";
	}

	if (!flags[FLAG_UV1_USE_TRIPLANAR]) {
		code += R"(
	vec2 base_uv = UV;
)";
	}

	if ((features[FEATURE_DETAIL] && detail_uv == DETAIL_UV_2) || (features[FEATURE_AMBIENT_OCCLUSION] && flags[FLAG_AO_ON_UV2]) || (features[FEATURE_EMISSION] && flags[FLAG_EMISSION_ON_UV2])) {
		// Don't add a newline if the UV assignment above is already performed,
		// so that UV1 and UV2 are closer to each other.
		if (flags[FLAG_UV1_USE_TRIPLANAR]) {
			code += "\n";
		}
		code += R"(	vec2 base_uv2 = UV2;
)";
	}

	if (features[FEATURE_HEIGHT_MAPPING] && flags[FLAG_UV1_USE_TRIPLANAR]) {
		// Display both resource name and albedo texture name.
		// Materials are often built-in to scenes, so displaying the resource name alone may not be meaningful.
		// On the other hand, albedo textures are almost always external to the scene.
		if (textures[TEXTURE_ALBEDO].is_valid()) {
			WARN_PRINT(vformat("%s (albedo %s): Height mapping is not supported on triplanar materials. Ignoring height mapping in favor of triplanar mapping.", get_path(), textures[TEXTURE_ALBEDO]->get_path()));
		} else if (!get_path().is_empty()) {
			WARN_PRINT(vformat("%s: Height mapping is not supported on triplanar materials. Ignoring height mapping in favor of triplanar mapping.", get_path()));
		} else {
			// Resource wasn't saved yet.
			WARN_PRINT("Height mapping is not supported on triplanar materials. Ignoring height mapping in favor of triplanar mapping.");
		}
	}

	// Heightmapping isn't supported at the same time as triplanar mapping.
	if (features[FEATURE_HEIGHT_MAPPING] && !flags[FLAG_UV1_USE_TRIPLANAR]) {
		// Binormal is negative due to mikktspace. Flipping it "unflips" it.
		code += R"(
	{
		// Height: Enabled
		vec3 view_dir = normalize(normalize(-VERTEX + EYE_OFFSET) * mat3(TANGENT * heightmap_flip.x, -BINORMAL * heightmap_flip.y, NORMAL));
)";

		if (deep_parallax) {
			// Multiply the heightmap scale by 0.01 to improve heightmap scale usability.
			code += R"(
		// Height Deep Parallax: Enabled
		float num_layers = mix(float(heightmap_max_layers), float(heightmap_min_layers), abs(dot(vec3(0.0, 0.0, 1.0), view_dir)));
		float layer_depth = 1.0 / num_layers;
		float current_layer_depth = 0.0;
		vec2 p = view_dir.xy * heightmap_scale * 0.01;
		vec2 delta = p / num_layers;
		vec2 ofs = base_uv;
)";
			if (flags[FLAG_INVERT_HEIGHTMAP]) {
				code += "		float depth = texture(texture_heightmap, ofs).r;\n";
			} else {
				code += "		float depth = 1.0 - texture(texture_heightmap, ofs).r;\n";
			}
			code += R"(
		float current_depth = 0.0;
		while (current_depth < depth) {
			ofs -= delta;
)";
			if (flags[FLAG_INVERT_HEIGHTMAP]) {
				code += "			depth = texture(texture_heightmap, ofs).r;\n";
			} else {
				code += "			depth = 1.0 - texture(texture_heightmap, ofs).r;\n";
			}
			code += R"(
			current_depth += layer_depth;
		}

		vec2 prev_ofs = ofs + delta;
		float after_depth = depth - current_depth;
)";
			if (flags[FLAG_INVERT_HEIGHTMAP]) {
				code += "		float before_depth = texture(texture_heightmap, prev_ofs).r - current_depth + layer_depth;\n";
			} else {
				code += "		float before_depth = (1.0 - texture(texture_heightmap, prev_ofs).r) - current_depth + layer_depth;\n";
			}
			code += R"(
		float weight = after_depth / (after_depth - before_depth);
		ofs = mix(ofs, prev_ofs, weight);
)";

		} else {
			if (flags[FLAG_INVERT_HEIGHTMAP]) {
				code += "		float depth = texture(texture_heightmap, base_uv).r;\n";
			} else {
				code += "		float depth = 1.0 - texture(texture_heightmap, base_uv).r;\n";
			}
			// Use offset limiting to improve the appearance of non-deep parallax.
			// This reduces the impression of depth, but avoids visible warping in the distance.
			// Multiply the heightmap scale by 0.01 to improve heightmap scale usability.
			code += "		vec2 ofs = base_uv - view_dir.xy * depth * heightmap_scale * 0.01;\n";
		}

		code += "		base_uv = ofs;\n";
		if (features[FEATURE_DETAIL] && detail_uv == DETAIL_UV_2) {
			code += "		base_uv2 -= ofs;\n";
		}

		code += "	}\n";
	}

	if (flags[FLAG_USE_POINT_SIZE]) {
		code += R"(
	// Use Point Size: Enabled
	vec4 albedo_tex = texture(texture_albedo, POINT_COORD);
)";
	} else {
		if (flags[FLAG_UV1_USE_TRIPLANAR]) {
			code += R"(
	vec4 albedo_tex = triplanar_texture(texture_albedo, uv1_power_normal, uv1_triplanar_pos);
)";
		} else {
			code += R"(
	vec4 albedo_tex = texture(texture_albedo, base_uv);
)";
		}
	}

	if (flags[FLAG_ALBEDO_TEXTURE_MSDF] && !flags[FLAG_UV1_USE_TRIPLANAR]) {
		code += R"(
	{
		// Albedo Texture MSDF: Enabled
		if (!OUTPUT_IS_SRGB) {
			albedo_tex.rgb = mix(
					vec3(1.0 + 0.055) * pow(albedo_tex.rgb, vec3(1.0 / 2.4)) - vec3(0.055),
					vec3(12.92) * albedo_tex.rgb,
					lessThan(albedo_tex.rgb, vec3(0.0031308)));
		}
		vec2 msdf_size = vec2(msdf_pixel_range) / vec2(albedo_texture_size);
)";
		if (flags[FLAG_USE_POINT_SIZE]) {
			code += "		vec2 dest_size = vec2(1.0) / fwidth(POINT_COORD);\n";
		} else {
			code += "		vec2 dest_size = vec2(1.0) / fwidth(base_uv);\n";
		}
		code += R"(
		float px_size = max(0.5 * dot(msdf_size, dest_size), 1.0);
		float d = msdf_median(albedo_tex.r, albedo_tex.g, albedo_tex.b);
		if (msdf_outline_size > 0.0) {
			float cr = clamp(msdf_outline_size, 0.0, (msdf_pixel_range / 2.0) - 1.0) / msdf_pixel_range;
			d = min(d, albedo_tex.a);
			albedo_tex.a = clamp((d - 0.5 + cr) * px_size, 0.0, 1.0);
		} else {
			albedo_tex.a = clamp((d - 0.5) * px_size + 0.5, 0.0, 1.0);
		}
		albedo_tex.rgb = vec3(1.0);
	}
)";
	} else if (flags[FLAG_ALBEDO_TEXTURE_FORCE_SRGB]) {
		code += R"(
	// Albedo Texture Force sRGB: Enabled
	albedo_tex.rgb = mix(
			pow((albedo_tex.rgb + vec3(0.055)) * (1.0 / (1.0 + 0.055)), vec3(2.4)),
			albedo_tex.rgb.rgb * (1.0 / 12.92),
			lessThan(albedo_tex.rgb, vec3(0.04045)));
)";
	}

	if (flags[FLAG_ALBEDO_FROM_VERTEX_COLOR]) {
		code += R"(
	// Vertex Color Use as Albedo: Enabled
	albedo_tex *= COLOR;

)";
	}
	code += "	ALBEDO = albedo.rgb * albedo_tex.rgb;\n";

	if (!orm) {
		if (flags[FLAG_UV1_USE_TRIPLANAR]) {
			code += R"(
	float metallic_tex = dot(triplanar_texture(texture_metallic, uv1_power_normal, uv1_triplanar_pos), metallic_texture_channel);
)";
		} else {
			code += R"(
	float metallic_tex = dot(texture(texture_metallic, base_uv), metallic_texture_channel);
)";
		}

		code += R"(	METALLIC = metallic_tex * metallic;
	SPECULAR = specular;
)";
		switch (roughness_texture_channel) {
			case TEXTURE_CHANNEL_RED: {
				code += R"(
	vec4 roughness_texture_channel = vec4(1.0, 0.0, 0.0, 0.0);
)";
			} break;
			case TEXTURE_CHANNEL_GREEN: {
				code += R"(
	vec4 roughness_texture_channel = vec4(0.0, 1.0, 0.0, 0.0);
)";
			} break;
			case TEXTURE_CHANNEL_BLUE: {
				code += R"(
	vec4 roughness_texture_channel = vec4(0.0, 0.0, 1.0, 0.0);
)";
			} break;
			case TEXTURE_CHANNEL_ALPHA: {
				code += R"(
	vec4 roughness_texture_channel = vec4(0.0, 0.0, 0.0, 1.0);
)";
			} break;
			case TEXTURE_CHANNEL_GRAYSCALE: {
				code += R"(
	vec4 roughness_texture_channel = vec4(0.333333, 0.333333, 0.333333, 0.0);
)";
			} break;
			case TEXTURE_CHANNEL_MAX:
				break; // Internal value, skip.
		}

		if (flags[FLAG_UV1_USE_TRIPLANAR]) {
			code += "	float roughness_tex = dot(triplanar_texture(texture_roughness, uv1_power_normal, uv1_triplanar_pos), roughness_texture_channel);\n";
		} else {
			code += "	float roughness_tex = dot(texture(texture_roughness, base_uv), roughness_texture_channel);\n";
		}
		code += R"(	ROUGHNESS = roughness_tex * roughness;
)";
	} else {
		if (flags[FLAG_UV1_USE_TRIPLANAR]) {
			code += R"(
	vec4 orm_tex = triplanar_texture(texture_orm, uv1_power_normal, uv1_triplanar_pos);
)";
		} else {
			code += R"(
	vec4 orm_tex = texture(texture_orm, base_uv);
)";
		}

		code += R"(	ROUGHNESS = orm_tex.g;
 	METALLIC = orm_tex.b;
)";
	}

	if (features[FEATURE_NORMAL_MAPPING]) {
		code += R"(
	// Normal Map: Enabled
)";
		if (flags[FLAG_UV1_USE_TRIPLANAR]) {
			code += "	NORMAL_MAP = triplanar_texture(texture_normal, uv1_power_normal, uv1_triplanar_pos).rgb;\n";
		} else {
			code += "	NORMAL_MAP = texture(texture_normal, base_uv).rgb;\n";
		}
		code += "	NORMAL_MAP_DEPTH = normal_scale;\n";
	}

	if (features[FEATURE_BENT_NORMAL_MAPPING]) {
		code += R"(
	// Bent Normal Map: Enabled
)";
		if (flags[FLAG_UV1_USE_TRIPLANAR]) {
			code += "	BENT_NORMAL_MAP = triplanar_texture(texture_bent_normal, uv1_power_normal, uv1_triplanar_pos).rgb;\n";
		} else {
			code += "	BENT_NORMAL_MAP = texture(texture_bent_normal, base_uv).rgb;\n";
		}
	}

	if (features[FEATURE_EMISSION]) {
		code += R"(
	// Emission: Enabled
)";
		if (flags[FLAG_EMISSION_ON_UV2]) {
			if (flags[FLAG_UV2_USE_TRIPLANAR]) {
				code += "	vec3 emission_tex = triplanar_texture(texture_emission, uv2_power_normal, uv2_triplanar_pos).rgb;\n";
			} else {
				code += "	vec3 emission_tex = texture(texture_emission, base_uv2).rgb;\n";
			}
		} else {
			if (flags[FLAG_UV1_USE_TRIPLANAR]) {
				code += "	vec3 emission_tex = triplanar_texture(texture_emission, uv1_power_normal, uv1_triplanar_pos).rgb;\n";
			} else {
				code += "	vec3 emission_tex = texture(texture_emission, base_uv).rgb;\n";
			}
		}

		if (emission_op == EMISSION_OP_ADD) {
			code += R"(	// Emission Operator: Add
	EMISSION = (emission.rgb + emission_tex) * emission_energy;
)";
		} else {
			code += R"(	// Emission Operator: Multiply
	EMISSION = (emission.rgb * emission_tex) * emission_energy;
)";
		}
		code += "	EMISSION_INDIRECT = emission_indirect_energy;\n";
	}

	if (features[FEATURE_REFRACTION]) {
		if (features[FEATURE_NORMAL_MAPPING]) {
			code += R"(
	// Refraction: Enabled (with normal map texture)
	vec3 unpacked_normal = NORMAL_MAP;
	unpacked_normal.xy = unpacked_normal.xy * 2.0 - 1.0;
	unpacked_normal.z = sqrt(max(0.0, 1.0 - dot(unpacked_normal.xy, unpacked_normal.xy)));
	vec3 ref_normal = normalize(mix(
			NORMAL,
			TANGENT * unpacked_normal.x + BINORMAL * unpacked_normal.y + NORMAL * unpacked_normal.z,
			NORMAL_MAP_DEPTH));
)";
		} else {
			code += R"(
	// Refraction: Enabled
	vec3 ref_normal = NORMAL;
)";
		}
		if (flags[FLAG_UV1_USE_TRIPLANAR]) {
			code += "	vec2 ref_ofs = SCREEN_UV - ref_normal.xy * dot(triplanar_texture(texture_refraction, uv1_power_normal, uv1_triplanar_pos), refraction_texture_channel) * refraction;\n";
		} else {
			code += "	vec2 ref_ofs = SCREEN_UV - ref_normal.xy * dot(texture(texture_refraction, base_uv), refraction_texture_channel) * refraction;\n";
		}
		code += R"(
	float ref_amount = 1.0 - albedo.a * albedo_tex.a;

	float refraction_depth_tex = textureLod(depth_texture, ref_ofs, 0.0).r;
	vec4 ndc = OUTPUT_IS_SRGB ? vec4(vec3(SCREEN_UV, refraction_depth_tex) * 2.0 - 1.0, 1.0) : vec4(SCREEN_UV * 2.0 - 1.0, refraction_depth_tex, 1.0);
	vec4 refraction_view_pos = INV_PROJECTION_MATRIX * ndc;
	refraction_view_pos.xyz /= refraction_view_pos.w;

	// If the depth buffer is lower then the model's Z position, use the refracted UV, otherwise use the normal screen UV.
	// At low depth differences, decrease refraction intensity to avoid sudden discontinuities.
	vec2 refraction_uv = mix(SCREEN_UV, ref_ofs, smoothstep(0.0, 1.0, VERTEX.z - refraction_view_pos.z));
)";
		if (!features[FEATURE_TRANSMISSION]) {
			// With Transmission, the transmission code below reads the screen at the refracted UV.
			code += R"(	EMISSION += textureLod(screen_texture, refraction_uv, ROUGHNESS * 8.0).rgb * ref_amount * EXPOSURE;
	ALBEDO *= 1.0 - ref_amount;
	// Force transparency on the material (required for refraction).
	ALPHA = 1.0;
)";
		}
	}

	if (features[FEATURE_TRANSMISSION]) {
		// Thin-walled transmission (glTF KHR_materials_transmission): the scene behind shows through, tinted
		// by the albedo, less the dielectric's Fresnel reflection, and blurred by roughness.
		if (flags[FLAG_UV1_USE_TRIPLANAR]) {
			code += "	float transmission_tex = triplanar_texture(texture_transmission, uv1_power_normal, uv1_triplanar_pos).r;\n";
		} else {
			code += "	float transmission_tex = texture(texture_transmission, base_uv).r;\n";
		}
		const char *transmission_uv = features[FEATURE_REFRACTION] ? "refraction_uv" : "SCREEN_UV";
		code += "	vec3 transmission_absorption = vec3(1.0);\n	vec3 transmission_scatter = vec3(0.0);\n	float transmission_lod = 0.0;\n";
		if (!transmission_thin_walled) {
			// Into a medium (glTF KHR_materials_volume, KHR_materials_ior): the view ray refracts by the IOR over
			// the depth behind the surface, and the light it finds is absorbed over that path (Beer-Lambert).
			transmission_uv = "transmission_uv";
			code += R"(	float transmission_depth_tex = textureLod(depth_texture, SCREEN_UV, 0.0).r;
	vec4 transmission_ndc = OUTPUT_IS_SRGB ? vec4(vec3(SCREEN_UV, transmission_depth_tex) * 2.0 - 1.0, 1.0) : vec4(SCREEN_UV * 2.0 - 1.0, transmission_depth_tex, 1.0);
	vec4 transmission_back = INV_PROJECTION_MATRIX * transmission_ndc;
	transmission_back.xyz /= transmission_back.w;
	// The view ray (VIEW points at the eye even in orthogonal projection).
	vec3 transmission_incident = PROJECTION_MATRIX[3][3] == 1.0 ? vec3(0.0, 0.0, -1.0) : normalize(VERTEX);
	vec3 transmission_ray = refract(transmission_incident, NORMAL, 1.0 / max(transmission_ior, 1.0));
	vec3 transmission_start = VERTEX;
	float transmission_inside = -1.0; // path inside the medium; below 0: up to what lies behind
	if (transmission_thickness > 0.0) {
		// A solid of this thickness (glTF KHR_materials_volume thicknessFactor): the ray leaves it through a
		// second surface and bends back there. Filament's solid refraction model: the object as a sphere,
		// the exit point thickness * -dot(N, ray) along the refracted ray, the exit normal from the sphere.
		float transmission_nor = dot(NORMAL, transmission_ray);
		transmission_inside = transmission_thickness * max(-transmission_nor, 0.0);
		transmission_start = VERTEX + transmission_ray * transmission_inside;
		vec3 transmission_exit_n = normalize(transmission_nor * transmission_ray - NORMAL * 0.5);
		vec3 transmission_out = refract(transmission_ray, transmission_exit_n, max(transmission_ior, 1.0));
		// Total internal reflection keeps the ray inside: carry on along it.
		transmission_ray = dot(transmission_out, transmission_out) > 0.0 ? transmission_out : transmission_ray;
	}
	vec4 transmission_clip = PROJECTION_MATRIX * vec4(transmission_start + transmission_ray * min(max(distance(transmission_back.xyz, VERTEX) - max(transmission_inside, 0.0), 0.0), 1.0e4), 1.0);
	vec2 transmission_uv = clamp(transmission_clip.xy / transmission_clip.w * 0.5 + 0.5, vec2(0.0), vec2(1.0));
	transmission_depth_tex = textureLod(depth_texture, transmission_uv, 0.0).r;
	transmission_ndc = OUTPUT_IS_SRGB ? vec4(vec3(transmission_uv, transmission_depth_tex) * 2.0 - 1.0, 1.0) : vec4(transmission_uv * 2.0 - 1.0, transmission_depth_tex, 1.0);
	vec4 transmission_found = INV_PROJECTION_MATRIX * transmission_ndc;
	transmission_found.xyz /= transmission_found.w;
	if (transmission_found.z > VERTEX.z) {
		// The refracted point is in front of the surface: read straight behind it instead.
		transmission_uv = SCREEN_UV;
		transmission_found = transmission_back;
	}
	// Solids (a thickness set): filter the read by its footprint (as texture LOD from UV derivatives, or a ray
	// cone's spread). Through a strongly curved solid (a thin rod of ice, a drop) the sphere model sends
	// neighbouring pixels to far apart points, and a sharp read of each speckles and dashes what lies behind; a
	// real lens averages over that spread. Flat panes map a pixel to about a pixel and stay sharp; open media
	// (water over a floor, no thickness) are not filtered, so a pool's floor keeps its detail.
	vec2 transmission_px = vec2(textureSize(screen_texture, 0));
	vec2 transmission_dx = dFdx(transmission_uv) * transmission_px;
	vec2 transmission_dy = dFdy(transmission_uv) * transmission_px;
	float transmission_footprint = max(max(dot(transmission_dx, transmission_dx), dot(transmission_dy, transmission_dy)), 1.0);
	transmission_lod = transmission_thickness > 0.0 ? clamp(0.5 * log2(transmission_footprint), 0.0, 6.0) : 0.0;
	if (transmission_attenuation_distance > 0.0) {
		float transmission_path = transmission_inside >= 0.0 ? transmission_inside : min(distance(transmission_found.xyz, VERTEX), 1.0e4);
		transmission_absorption = pow(max(transmission_attenuation_color.rgb, vec3(1.0e-4)), vec3(transmission_path / transmission_attenuation_distance));
	}
	// What the medium scatters back looks, after many bounces, like a diffuse surface of its multi-scatter
	// colour (Kulla and Conty 2017, as glTF KHR_materials_scatter defines it), in the share the depth hides.
	transmission_scatter = transmission_scatter_color.rgb * (transmission_scatter_strength * (1.0 - transmission_absorption));
)";
		}
		code += vformat(R"(	// Transmission: Enabled
	float transmission_amount = clamp(transmission * transmission_tex, 0.0, 1.0) * (1.0 - METALLIC);
	float transmission_f0 = 0.16 * SPECULAR * SPECULAR;
	float transmission_fresnel = transmission_f0 + (1.0 - transmission_f0) * pow(1.0 - clamp(dot(NORMAL, VIEW), 0.0, 1.0), 5.0);
	EMISSION += textureLod(screen_texture, %s, max(ROUGHNESS * 8.0, transmission_lod)).rgb * ALBEDO * transmission_absorption * (transmission_amount * (1.0 - transmission_fresnel)) * EXPOSURE;
	ALBEDO *= 1.0 - transmission_amount;
	ALBEDO += transmission_scatter * transmission_amount;
	// Force transparency on the material (required to read the screen behind it).
	ALPHA = 1.0;
)",
				transmission_uv);
	} else if (features[FEATURE_REFRACTION]) {
		// Refraction already set ALPHA.
	} else if (transparency != TRANSPARENCY_DISABLED || flags[FLAG_USE_SHADOW_TO_OPACITY] || (distance_fade == DISTANCE_FADE_PIXEL_ALPHA) || proximity_fade_enabled) {
		code += "	ALPHA *= albedo.a * albedo_tex.a;\n";
	}
	if (transparency == TRANSPARENCY_ALPHA_HASH) {
		code += "	ALPHA_HASH_SCALE = alpha_hash_scale;\n";
	} else if (transparency == TRANSPARENCY_ALPHA_SCISSOR) {
		code += "	ALPHA_SCISSOR_THRESHOLD = alpha_scissor_threshold;\n";
	}
	if (alpha_antialiasing_mode != ALPHA_ANTIALIASING_OFF && (transparency == TRANSPARENCY_ALPHA_HASH || transparency == TRANSPARENCY_ALPHA_SCISSOR)) {
		code += "	ALPHA_ANTIALIASING_EDGE = alpha_antialiasing_edge;\n";
		code += "	ALPHA_TEXTURE_COORDINATE = UV * vec2(albedo_texture_size);\n";
	}

	if (proximity_fade_enabled) {
		code += R"(
	// Proximity Fade: Enabled
	float proximity_depth_tex = SCENE_DEPTH;
	vec4 ndc = OUTPUT_IS_SRGB ? vec4(vec3(SCREEN_UV, proximity_depth_tex) * 2.0 - 1.0, 1.0) : vec4(SCREEN_UV * 2.0 - 1.0, proximity_depth_tex, 1.0);
	vec4 proximity_view_pos = INV_PROJECTION_MATRIX * ndc;
	proximity_view_pos.xyz /= proximity_view_pos.w;
	ALPHA *= clamp(1.0 - smoothstep(proximity_view_pos.z + proximity_fade_distance, proximity_view_pos.z, VERTEX.z), 0.0, 1.0);
)";
	}

	if (distance_fade != DISTANCE_FADE_DISABLED) {
		// Use the slightly more expensive circular fade (distance to the object) instead of linear
		// (Z distance), so that the fade is always the same regardless of the camera angle.
		if ((distance_fade == DISTANCE_FADE_OBJECT_DITHER || distance_fade == DISTANCE_FADE_PIXEL_DITHER)) {
			code += "\n	{";

			if (distance_fade == DISTANCE_FADE_OBJECT_DITHER) {
				code += R"(
		// Distance Fade: Object Dither
		float fade_distance = length((VIEW_MATRIX * MODEL_MATRIX[3]));
)";
			} else {
				code += R"(
		// Distance Fade: Pixel Dither
		float fade_distance = length(VERTEX);
)";
			}
			code += R"(
		// Use interleaved gradient noise, which is fast but still looks good.
		const vec3 magic = vec3(0.06711056, 0.00583715, 52.9829189);
		float fade = clamp(smoothstep(distance_fade_min, distance_fade_max, fade_distance), 0.0, 1.0);
		// Use a hard cap to prevent a few stray pixels from remaining when past the fade-out distance.
		if (fade < 0.001 || fade < fract(magic.z * fract(dot(DITHER_COORD, magic.xy)))) {
			discard;
		}
	}
)";
		} else {
			code += R"(
	// Distance Fade: Pixel Alpha
	ALPHA *= clamp(smoothstep(distance_fade_min, distance_fade_max, length(VERTEX)), 0.0, 1.0);
)";
		}
	}

	if (features[FEATURE_RIM]) {
		code += R"(
	// Rim: Enabled
)";
		if (flags[FLAG_UV1_USE_TRIPLANAR]) {
			code += "	vec2 rim_tex = triplanar_texture(texture_rim, uv1_power_normal, uv1_triplanar_pos).xy;\n";
		} else {
			code += "	vec2 rim_tex = texture(texture_rim, base_uv).xy;\n";
		}
		code += R"(	RIM = rim * rim_tex.x;
	RIM_TINT = rim_tint * rim_tex.y;
)";
	}

	if (features[FEATURE_CLEARCOAT]) {
		code += R"(
	// Clearcoat: Enabled
)";
		if (flags[FLAG_UV1_USE_TRIPLANAR]) {
			code += "	vec2 clearcoat_tex = triplanar_texture(texture_clearcoat, uv1_power_normal, uv1_triplanar_pos).xy;\n";
		} else {
			code += "	vec2 clearcoat_tex = texture(texture_clearcoat, base_uv).xy;\n";
		}
		code += R"(	CLEARCOAT = clearcoat * clearcoat_tex.x;
	CLEARCOAT_ROUGHNESS = clearcoat_roughness * clearcoat_tex.y;
)";
	}

	if (features[FEATURE_ANISOTROPY]) {
		code += R"(
	// Anisotropy: Enabled
)";
		if (flags[FLAG_UV1_USE_TRIPLANAR]) {
			code += "	vec3 anisotropy_tex = triplanar_texture(texture_flowmap, uv1_power_normal, uv1_triplanar_pos).rga;\n";
		} else {
			code += "	vec3 anisotropy_tex = texture(texture_flowmap, base_uv).rga;\n";
		}
		code += R"(	ANISOTROPY = anisotropy_ratio * anisotropy_tex.b;
	ANISOTROPY_FLOW = anisotropy_tex.rg * 2.0 - 1.0;
)";
	}

	if (features[FEATURE_HAIR]) {
		// The rasterizer's stand-in for the path tracer's fibre scattering: GGX stretched across
		// the strands (rough around the fibre, smooth along it), as Kajiya-Kay's highlight band.
		code += "	// Hair: Enabled\n";
		if (flags[FLAG_UV1_USE_TRIPLANAR]) {
			code += "	float hair_mask = dot(triplanar_texture(texture_hair_mask, uv1_power_normal, uv1_triplanar_pos), hair_mask_texture_channel);\n";
		} else {
			code += "	float hair_mask = dot(texture(texture_hair_mask, base_uv), hair_mask_texture_channel);\n";
		}
		if (hair_color_mode == HAIR_COLOR_MELANIN) {
			// The colour a mass of such fibres shows: Chiang et al. 2016's colour-to-absorption fit, inverted.
			code += R"(	float hair_m = -log(max(1.0 - hair_melanin, 1e-4));
	vec3 hair_sigma = hair_m * ((1.0 - hair_melanin_redness) * vec3(0.506, 0.841, 1.653) + hair_melanin_redness * vec3(0.343, 0.733, 1.924));
	float hair_bn = clamp(hair_radial_roughness, 0.01, 1.0);
	float hair_d = 5.969 - 0.215 * hair_bn + 2.532 * hair_bn * hair_bn - 10.73 * pow(hair_bn, 3.0) + 5.574 * pow(hair_bn, 4.0) + 0.245 * pow(hair_bn, 5.0);
	ALBEDO = mix(ALBEDO, exp(-sqrt(hair_sigma) * hair_d), hair_mask);
)";
		}
		code += R"(	vec2 hair_dir_ts = normalize(hair_flow + vec2(1e-6, 0.0));
	ROUGHNESS = mix(ROUGHNESS, hair_roughness, hair_mask);
	METALLIC *= 1.0 - hair_mask;
	ANISOTROPY = mix(ANISOTROPY, 0.8, hair_mask);
	ANISOTROPY_FLOW = mix(ANISOTROPY_FLOW, vec2(-hair_dir_ts.y, hair_dir_ts.x), hair_mask);
)";
	}

	if (features[FEATURE_AMBIENT_OCCLUSION]) {
		code += R"(
	// Ambient Occlusion: Enabled
)";
		if (!orm) {
			if (flags[FLAG_AO_ON_UV2]) {
				if (flags[FLAG_UV2_USE_TRIPLANAR]) {
					code += "	AO = dot(triplanar_texture(texture_ambient_occlusion, uv2_power_normal, uv2_triplanar_pos), ao_texture_channel);\n";
				} else {
					code += "	AO = dot(texture(texture_ambient_occlusion, base_uv2), ao_texture_channel);\n";
				}
			} else {
				if (flags[FLAG_UV1_USE_TRIPLANAR]) {
					code += "	AO = dot(triplanar_texture(texture_ambient_occlusion, uv1_power_normal, uv1_triplanar_pos), ao_texture_channel);\n";
				} else {
					code += "	AO = dot(texture(texture_ambient_occlusion, base_uv), ao_texture_channel);\n";
				}
			}
		} else {
			code += "	AO = orm_tex.r;\n";
		}

		code += "	AO_LIGHT_AFFECT = ao_light_affect;\n";
	}

	if (features[FEATURE_SUBSURFACE_SCATTERING]) {
		code += R"(
	// Subsurface Scattering: Enabled
)";
		if (flags[FLAG_UV1_USE_TRIPLANAR]) {
			code += "	float sss_tex = triplanar_texture(texture_subsurface_scattering, uv1_power_normal, uv1_triplanar_pos).r;\n";
		} else {
			code += "	float sss_tex = texture(texture_subsurface_scattering, base_uv).r;\n";
		}
		code += "	SSS_STRENGTH = subsurface_scattering_strength * sss_tex;\n";
	}

	if (features[FEATURE_SUBSURFACE_TRANSMITTANCE]) {
		code += R"(
	// Subsurface Scattering Transmittance: Enabled
)";
		if (flags[FLAG_UV1_USE_TRIPLANAR]) {
			code += "	vec4 trans_color_tex = triplanar_texture(texture_subsurface_transmittance, uv1_power_normal, uv1_triplanar_pos);\n";
		} else {
			code += "	vec4 trans_color_tex = texture(texture_subsurface_transmittance, base_uv);\n";
		}
		code += "	SSS_TRANSMITTANCE_COLOR = transmittance_color * trans_color_tex;\n";

		code += R"(	SSS_TRANSMITTANCE_DEPTH = transmittance_depth;
	SSS_TRANSMITTANCE_BOOST = transmittance_boost;
)";
	}

	if (features[FEATURE_BACKLIGHT]) {
		code += R"(
	// Backlight: Enabled
)";
		if (flags[FLAG_UV1_USE_TRIPLANAR]) {
			code += "	vec3 backlight_tex = triplanar_texture(texture_backlight, uv1_power_normal, uv1_triplanar_pos).rgb;\n";
		} else {
			code += "	vec3 backlight_tex = texture(texture_backlight, base_uv).rgb;\n";
		}
		code += "	BACKLIGHT = (backlight.rgb + backlight_tex);\n";
	}

	if (features[FEATURE_DETAIL]) {
		code += R"(
	// Detail: Enabled
)";
		const bool triplanar = (flags[FLAG_UV1_USE_TRIPLANAR] && detail_uv == DETAIL_UV_1) || (flags[FLAG_UV2_USE_TRIPLANAR] && detail_uv == DETAIL_UV_2);
		if (triplanar) {
			const String tp_uv = detail_uv == DETAIL_UV_1 ? "uv1" : "uv2";
			code += vformat(R"(	vec4 detail_tex = triplanar_texture(texture_detail_albedo, %s_power_normal, %s_triplanar_pos);
	vec4 detail_norm_tex = triplanar_texture(texture_detail_normal, %s_power_normal, %s_triplanar_pos);
)",
					tp_uv, tp_uv, tp_uv, tp_uv);
		} else {
			const String det_uv = detail_uv == DETAIL_UV_1 ? "base_uv" : "base_uv2";
			code += vformat(R"(	vec4 detail_tex = texture(texture_detail_albedo, %s);
	vec4 detail_norm_tex = texture(texture_detail_normal, %s);
)",
					det_uv, det_uv);
		}

		if (flags[FLAG_UV1_USE_TRIPLANAR]) {
			code += "	vec4 detail_mask_tex = triplanar_texture(texture_detail_mask, uv1_power_normal, uv1_triplanar_pos);\n";
		} else {
			code += "	vec4 detail_mask_tex = texture(texture_detail_mask, base_uv);\n";
		}

		switch (detail_blend_mode) {
			case BLEND_MODE_MIX: {
				code += R"(
	// Detail Blend Mode: Mix
	vec3 detail = mix(ALBEDO.rgb, detail_tex.rgb, detail_tex.a);
)";
			} break;
			case BLEND_MODE_ADD: {
				code += R"(
	// Detail Blend Mode: Add
	vec3 detail = mix(ALBEDO.rgb, ALBEDO.rgb + detail_tex.rgb, detail_tex.a);
)";
			} break;
			case BLEND_MODE_SUB: {
				code += R"(
	// Detail Blend Mode: Subtract
	vec3 detail = mix(ALBEDO.rgb, ALBEDO.rgb - detail_tex.rgb, detail_tex.a);
)";
			} break;
			case BLEND_MODE_MUL: {
				code += R"(
	// Detail Blend Mode: Multiply
	vec3 detail = mix(ALBEDO.rgb, ALBEDO.rgb * detail_tex.rgb, detail_tex.a);
)";
			} break;
			case BLEND_MODE_PREMULT_ALPHA:
			case BLEND_MODE_OIT: {
				// This is unlikely to ever be used for detail textures, and in order for it to function in the editor, another bit must be used in MaterialKey,
				// but there are only 5 bits left, so I'm going to leave this disabled unless it's actually requested.
				//code += "\tvec3 detail = (1.0-detail_tex.a)*ALBEDO.rgb+detail_tex.rgb;\n";
			} break;
			case BLEND_MODE_MAX:
				break; // Internal value, skip.
		}

		code += R"(	vec3 detail_norm = mix(NORMAL_MAP, detail_norm_tex.rgb, detail_tex.a);
	NORMAL_MAP = mix(NORMAL_MAP, detail_norm, detail_mask_tex.r);
	ALBEDO.rgb = mix(ALBEDO.rgb, detail, detail_mask_tex.r);
)";
	}

	if (features[FEATURE_GROUND_DEFORM] && ground_deform_patch) {
		// Turned ground (docs/ideas/ground-deform.md): darker and, wet, smoother where freshly dug; the path
		// tracer applies the same factors (scene_raytracing_raygen.glsl).
		code += R"(	vec3 ground_wet = vec3(0.0);
	float ground_fp = 2.0 / (abs(PROJECTION_MATRIX[1][1]) * VIEWPORT_SIZE.y);
	ground_fp = PROJECTION_MATRIX[3][3] != 0.0 ? ground_fp : length(VERTEX) * ground_fp;
	// The ground under the pixel, read once for all the mud's detail (ground_mud_prepare()).
	vec4 ground_d;
	vec4 ground_h4;
	vec4 ground_mud;
	ground_mud_prepare((INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz, ground_d, ground_h4, ground_mud);
	vec2 ground_rim = ground_mud_rim(ground_mud); // drying mud's and sand's rims and floors
	{
		vec2 gd_tint = ground_mud_rim_tint(vec2(ground_d.b, ground_d.a < 0.0 ? 1.0 : ground_d.a), ground_rim); // ground_deform_tint()
		ALBEDO *= gd_tint.x;
		ALBEDO = min(ALBEDO * ground_mud_subsoil((INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xz, ground_d.r, (INV_VIEW_MATRIX * vec4(NORMAL, 0.0)).y, ground_mud.x), vec3(0.9)); // a deep rut's subsoil
		// The field's millimetre relief (a swash mark's lip, a print's rim) is finer than the shadow map can shade:
		// raster only, as SSAO is, its curvature lightens what stands up and darkens the foot of it, the depth
		// buffer's unsharp mask (Luft, Colditz and Deussen 2006) on the field's own heights a texel and a half
		// round. The path tracer shadows it for real.
		{
			vec2 gdp = (INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xz;
			float gde = 1.5 * max(mix(ground_deform_rect.w, ground_deform_near_rect.w, ground_deform_near_weight(gdp)), 1e-3);
			float gdk = 1.0 - smoothstep(0.5 * gde, 1.5 * gde, ground_fp);
			if (gdk > 0.0) {
				float gh0 = ground_deform_relief(gdp);
				float gh1 = ground_deform_relief(gdp + vec2(gde, 0.0));
				float gh2 = ground_deform_relief(gdp - vec2(gde, 0.0));
				float gh3 = ground_deform_relief(gdp + vec2(0.0, gde));
				float gh4 = ground_deform_relief(gdp - vec2(0.0, gde));
				float ghm = 0.25 * (gh1 + gh2 + gh3 + gh4);
				// Only millimetre relief: where the heights round it span centimetres (a tread's lugs, a rut's wall)
				// the geometry is there for the shadow map and the path tracer to shade for real, and this term made
				// it read far darker in raster than traced.
				float gspan = max(max(max(gh1, gh2), max(gh3, gh4)), gh0) - min(min(min(gh1, gh2), min(gh3, gh4)), gh0);
				// Faded out over the field's outer fifth, so its square has no edge on the ground past it.
				vec2 gdr = min(gdp - ground_deform_rect.xy, ground_deform_rect.xy + ground_deform_rect.z - gdp);
				float gcv = clamp((gh0 - ghm) / 0.0015, -1.0, 1.0) * gdk * (1.0 - smoothstep(0.004, 0.01, gspan)) * smoothstep(0.0, 0.2 * ground_deform_rect.z, min(gdr.x, gdr.y));
				ALBEDO *= 1.0 + (gcv > 0.0 ? 0.35 : 0.4) * gcv;
			}
		}
		// The sheen of freshly pressed ground is the sole's smear on the floor: the walls it tears keep their
		// roughness. On a print's curved wall the sheen made a mirror-sharp spot of sun.
		float gd_up = smoothstep(0.5, 0.85, (INV_VIEW_MATRIX * vec4(NORMAL, 0.0)).y);
		ROUGHNESS = clamp(ROUGHNESS * mix(1.0, gd_tint.y, gd_up), 0.0, 1.0);
		vec3 gr_sort;
		// The dune field's colour at this scale (GroundSurface3D dune_tone), on the sand.
		{
			vec3 gwp = (INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz;
			vec4 gsa = ground_sand_at(gwp.xz);
			if (gsa.y > 0.0) {
				float gny = (INV_VIEW_MATRIX * vec4(NORMAL, 0.0)).y;
				vec3 gdt = mix(ground_dune_tone(gwp.xz, gny, -1.0), ground_dune_tone(gwp.xz, gny, gsa.x), gsa.z);
				ALBEDO *= mix(vec3(1.0), gdt, gsa.y);
				// Dust devil tracks (GroundSurface3D add_scour): the darker sand where the fines went.
				ALBEDO *= mix(vec3(1.0), ground_scour_tone(ground_sand_scour_at(gwp.xz)), gsa.y);
				// Granule ripples on the interdune lag (GroundSurface3D granule_ripples), across the dune-building wind.
				vec4 gm5 = ground_sand_meta5();
				if (gm5.z > 0.5) {
					vec3 ggt;
					vec2 ggs = ground_granule_ripples(gwp.xz, gsa.y * gsa.z * gsa.w * ground_dune_lag(gwp.xz, gny, gsa.x), gm5.xy, length(VERTEX) * 2.0 / (abs(PROJECTION_MATRIX[1][1]) * VIEWPORT_SIZE.y), ggt);
					ALBEDO *= ggt;
					if (ggs != vec2(0.0)) {
						NORMAL = normalize(NORMAL - (VIEW_MATRIX * vec4(ggs.x, 0.0, ggs.y, 0.0)).xyz);
					}
				}
				// Rain pits (GroundSurface3D rain_pits) on the sand the last rain fell on; none in prints (their sand
				// was turned, or the rain softened them).
				vec4 gm6 = ground_sand_meta6();
				if (gm6.x > 0.0) {
					float gpt;
					vec2 gps = ground_rain_pits(gwp.xz, gm6.x * gsa.y * (1.0 - smoothstep(0.003, 0.008, abs(ground_deform_relief(gwp.xz)))), gm6.z, length(VERTEX) * 2.0 / (abs(PROJECTION_MATRIX[1][1]) * VIEWPORT_SIZE.y), gpt);
					ALBEDO *= gpt;
					if (gps != vec2(0.0)) {
						NORMAL = normalize(NORMAL - (VIEW_MATRIX * vec4(gps.x, 0.0, gps.y, 0.0)).xyz);
					}
				}
			}
		}
		vec3 gr_far = ground_ripple_far_slope((INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xz, length(VERTEX) * 2.0 / (abs(PROJECTION_MATRIX[1][1]) * VIEWPORT_SIZE.y), (INV_VIEW_MATRIX * vec4(NORMAL, 0.0)).y, -1.0, gr_sort);
		if (gr_far.xy != vec2(0.0)) {
			NORMAL = normalize(NORMAL - (VIEW_MATRIX * vec4(gr_far.x, 0.0, gr_far.y, 0.0)).xyz);
		}
		ALBEDO *= gr_far.z * gr_sort;
		ground_wet = ground_wet_at((INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz, (INV_VIEW_MATRIX * vec4(NORMAL, 0.0)).xyz);
		ground_wet.x = ground_mud_wetness(ground_wet.x, ground_rim); // rims dry first
		// Adhesion warts (GroundSurface3D adhesion_warts) where blown dry sand sticks to damp sand (the pool's own
		// water covers them where it stands).
		{
			vec4 gm7 = ground_sand_meta7();
			if (gm7.z > 0.0) {
				vec2 gax = (INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xz;
				float gdamp = smoothstep(0.15, 0.3, ground_wet.x);
				float gcap;
				vec2 gas = ground_adhesion_warts(gax, gm7.z * gdamp * ground_sand_at(gax).y, gm7.xy, length(VERTEX) * 2.0 / (abs(PROJECTION_MATRIX[1][1]) * VIEWPORT_SIZE.y), gcap);
				if (gas != vec2(0.0)) {
					NORMAL = normalize(NORMAL - (VIEW_MATRIX * vec4(gas.x, 0.0, gas.y, 0.0)).xyz);
				}
				ground_wet.x *= 1.0 - 0.8 * gcap;
			}
		}
		// Loose sand shows its grains' colours (sand_glints).
		if (ground_wet.z > 0.0) {
			ALBEDO *= mix(1.0, ground_grain_speckle((INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz, ground_fp), ground_wet.z);
		}
	}
)";
	} else if (features[FEATURE_GROUND_DEFORM]) {
		// The terrain round the patch: the ground's pore water carries on over it (the far lattice), so wet ground
		// has no edge where the patch tucks under the terrain. No grains here: they show on the patch only.
		code += R"(	vec3 ground_wet = ground_wet_at((INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz, (INV_VIEW_MATRIX * vec4(NORMAL, 0.0)).xyz);
	ground_wet.z = 0.0;
	// The dune field's wind ripples past the patch (GroundSurface3D far_ripples), as on the patch past its window.
	{
		// Adhesion warts (GroundSurface3D adhesion_warts) where blown dry sand sticks to damp sand (the pool's own
		// water covers them where it stands).
		{
			vec4 gm7 = ground_sand_meta7();
			if (gm7.z > 0.0) {
				vec2 gax = (INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xz;
				float gdamp = smoothstep(0.15, 0.3, ground_wet.x);
				float gcap;
				vec2 gas = ground_adhesion_warts(gax, gm7.z * gdamp * ground_sand_at(gax).y, gm7.xy, length(VERTEX) * 2.0 / (abs(PROJECTION_MATRIX[1][1]) * VIEWPORT_SIZE.y), gcap);
				if (gas != vec2(0.0)) {
					NORMAL = normalize(NORMAL - (VIEW_MATRIX * vec4(gas.x, 0.0, gas.y, 0.0)).xyz);
				}
				ground_wet.x *= 1.0 - 0.8 * gcap;
			}
		}

		vec3 gr_sort;
		// The dune field's colour at this scale (GroundSurface3D dune_tone), on the sand.
		{
			vec3 gwp = (INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz;
			vec4 gsa = ground_sand_at(gwp.xz);
			if (gsa.y > 0.0) {
				float gny = (INV_VIEW_MATRIX * vec4(NORMAL, 0.0)).y;
				vec3 gdt = mix(ground_dune_tone(gwp.xz, gny, -1.0), ground_dune_tone(gwp.xz, gny, gsa.x), gsa.z);
				ALBEDO *= mix(vec3(1.0), gdt, gsa.y);
				// Dust devil tracks (GroundSurface3D add_scour): the darker sand where the fines went.
				ALBEDO *= mix(vec3(1.0), ground_scour_tone(ground_sand_scour_at(gwp.xz)), gsa.y);
				// Granule ripples on the interdune lag (GroundSurface3D granule_ripples), across the dune-building wind.
				vec4 gm5 = ground_sand_meta5();
				if (gm5.z > 0.5) {
					vec3 ggt;
					vec2 ggs = ground_granule_ripples(gwp.xz, gsa.y * gsa.z * gsa.w * ground_dune_lag(gwp.xz, gny, gsa.x), gm5.xy, length(VERTEX) * 2.0 / (abs(PROJECTION_MATRIX[1][1]) * VIEWPORT_SIZE.y), ggt);
					ALBEDO *= ggt;
					if (ggs != vec2(0.0)) {
						NORMAL = normalize(NORMAL - (VIEW_MATRIX * vec4(ggs.x, 0.0, ggs.y, 0.0)).xyz);
					}
				}
				// Rain pits (GroundSurface3D rain_pits) on the sand the last rain fell on; none in prints (their sand
				// was turned, or the rain softened them).
				vec4 gm6 = ground_sand_meta6();
				if (gm6.x > 0.0) {
					float gpt;
					vec2 gps = ground_rain_pits(gwp.xz, gm6.x * gsa.y * (1.0 - smoothstep(0.003, 0.008, abs(ground_deform_relief(gwp.xz)))), gm6.z, length(VERTEX) * 2.0 / (abs(PROJECTION_MATRIX[1][1]) * VIEWPORT_SIZE.y), gpt);
					ALBEDO *= gpt;
					if (gps != vec2(0.0)) {
						NORMAL = normalize(NORMAL - (VIEW_MATRIX * vec4(gps.x, 0.0, gps.y, 0.0)).xyz);
					}
				}
			}
		}
		vec3 gr_far = ground_ripple_far_slope((INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xz, length(VERTEX) * 2.0 / (abs(PROJECTION_MATRIX[1][1]) * VIEWPORT_SIZE.y), (INV_VIEW_MATRIX * vec4(NORMAL, 0.0)).y, -1.0, gr_sort);
		if (gr_far.xy != vec2(0.0)) {
			NORMAL = normalize(NORMAL - (VIEW_MATRIX * vec4(gr_far.x, 0.0, gr_far.y, 0.0)).xyz);
		}
		ALBEDO *= gr_far.z * gr_sort;
	}
)";
	}
	if (features[FEATURE_GROUND_DEFORM]) {
		if (!features[FEATURE_WETNESS]) {
			// Pore water (sand stage 4) darkens the sand (Lekner and Dorf 1988, as weather_wetness_apply(); sand wets
			// through) and smooths it (Lagarde 2013, porosity 0.6).
			code += R"(	{
		float gw_f = mix(1.0, 0.2, (1.0 - METALLIC) * 0.6);
		ALBEDO = mix(ALBEDO, ALBEDO * 0.525 / (1.0 - 0.475 * ALBEDO), ground_wet.x * (1.0 - METALLIC));
		ROUGHNESS *= mix(1.0, gw_f, 0.5 * ground_wet.x);
	}
)";
		}
	}

	if (features[FEATURE_WETNESS]) {
		// Wet surfaces, Lagarde 2013 ("Water drop 3b"): water in the pores darkens porous
		// surfaces and smooths them. The path tracer applies the same lines
		// (scene_raytracing_raygen.glsl), from the same inputs.
		code += R"(
	// Wetness: Enabled
	float wet = wetness_amount;
)";
		// Printed ground shapes where a wet track's water lies by its own prints (ground_contact_shape()).
		const String wet_at = features[FEATURE_GROUND_DEFORM]
				? String("weather_wetness_at((INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz, ground_contact_shape((INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xz))")
				: String("weather_wetness_at((INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz)");
		if (wetness_from_weather && wetness_canopy) {
			// A canopy stays wet while it holds the water it intercepted (Rutter's store, WeatherMap3D), after the
			// ground has begun to dry.
			code += "\twet *= max(" + wet_at + ", weather_canopy_wetness_at((INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz));\n";
		} else if (wetness_from_weather) {
			code += "\twet *= " + wet_at + ";\n";
		}
		if (wetness_from_weather && !wetness_canopy) {
			// Walls run with the rain they catch, in streaks (rain_surface_wetness(), the path tracer's same lines).
			code += R"(	{
		vec3 sr_wp = (INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz;
		vec3 sr_n = normalize((INV_VIEW_MATRIX * vec4(NORMAL, 0.0)).xyz);
)";
			code += wetness_moving ? "\t\tvec3 sr_air = -rain_slipstream;\n\t\tfloat sr_run = wetness_amount * (1.0 - clamp(rain_wipe, 0.0, 1.0));\n" : "\t\tvec3 sr_air = vec3(0.0);\n\t\tfloat sr_run = wetness_amount;\n";
			code += R"(		vec4 sr = weather_surface_rain(sr_wp, sr_n, sr_air);
		vec3 sr_fw = fwidth(sr_wp);
		float sr_streaks = rain_wall_streaks(sr_wp, sr_n, sr.zw, max(max(sr_fw.x, sr_fw.y), sr_fw.z));
		wet = rain_surface_wetness(wet, sr_run, sr_n, sr, sr_streaks);
	}
)";
		}
		if (features[FEATURE_GROUND_DEFORM]) {
			code += "\twet = max(wet, ground_wet.x);\n";
		}
		if (wetness_body) {
			// A body's own water (docs/ideas/wet-skin.md): the rain's drops, and the band it waded or swam through up to
			// a wavering line. Water clings to a body on every face, so where the body's water leads, the face's own
			// facing no longer thins it; drops stand on it as on a leaf (skin's water contact angle is 80 to 113
			// degrees: Ginn et al. 1968, Beilstein J. Nanotechnol. 5:147) through rain_surface_beads().
			if (!wetness_from_weather) {
				code += "\twet = 0.0; // the body's water is all its wetness: wetness_amount only scales it\n";
			}
			code += R"(	float bw_ny = (INV_VIEW_MATRIX * vec4(NORMAL, 0.0)).y;
	vec3 bw_wp = (INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz;
	float bw = body_wet_at(body_wet, bw_wp) * wetness_amount;
	if (bw > wet) {
		wet = bw;
		bw_ny = 1.0;
	}
)";
		} else {
			code += "\tfloat bw_ny = (INV_VIEW_MATRIX * vec4(NORMAL, 0.0)).y;\n";
		}
		code += R"(	weather_wetness_apply(wet, bw_ny, METALLIC, wetness_porosity, ALBEDO, ROUGHNESS);
)";
		if (wetness_body) {
			code += R"(	{
		vec3 bead_n = normalize((INV_VIEW_MATRIX * vec4(NORMAL, 0.0)).xyz);
		vec3 bead_fw = fwidth(bw_wp);
		float bead_fp = max(max(bead_fw.x, bead_fw.y), bead_fw.z);
		vec4 bead = rain_surface_beads(bw_wp, bead_n, bw * smoothstep(-0.8, 0.3, bead_n.y), bead_fp);
		if (bead.w > 0.0) {
			NORMAL = normalize(NORMAL - (VIEW_MATRIX * vec4(bead.xyz, 0.0)).xyz);
			ROUGHNESS = mix(ROUGHNESS, 0.05, bead.w);
			SPECULAR = mix(SPECULAR, 0.5, bead.w);
		}
	}
)";
		}
		if (wetness_from_weather && !wetness_canopy && wetness_standing_water && transparency == TRANSPARENCY_DISABLED && !features[FEATURE_TRANSMISSION]) {
			// Standing water (Lagarde 2013, "Water drop 3b", accumulated water): the weather's pooled water on a level
			// enough face (weather_surface_puddle(), mm above the lowest point) fills the face's relief from the lowest
			// up (rain_standing_relief()); under it the surface is water's: smooth, F0 0.02, its own texture's relief
			// drowned, with the raindrop rings on it. The path tracer has the same lines (scene_raytracing_raygen.glsl).
			code += R"(	{
		vec3 sw_wp = (INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz;
		vec3 sw_n = normalize((INV_VIEW_MATRIX * vec4(NORMAL, 0.0)).xyz);
		float sw_mm = weather_surface_puddle(sw_wp, sw_n) * wetness_amount;
		if (sw_mm > 0.0) {
			vec3 sw_fw = fwidth(sw_wp);
			float sw_fp = max(max(sw_fw.x, sw_fw.y), sw_fw.z);
			float sw_c = rain_standing_cover(sw_mm, rain_standing_relief(sw_wp.xz), wetness_standing_relief, sw_fp);
			if (sw_c > 0.0) {
				ROUGHNESS = mix(ROUGHNESS, 0.02, sw_c);
				SPECULAR = mix(SPECULAR, 0.25, sw_c);
				ALBEDO *= mix(1.0, 0.85, sw_c); // the water's own absorption over the soaked surface
)";
			if (features[FEATURE_NORMAL_MAPPING]) {
				code += "\t\t\t\tNORMAL_MAP_DEPTH *= 1.0 - sw_c;\n";
			}
			code += R"(				vec3 sw_rr = rain_ripples(sw_wp.xz, TIME, weather_rainfall_at(sw_wp), sw_fp);
				NORMAL = normalize(NORMAL - (VIEW_MATRIX * vec4(sw_rr.x, 0.0, sw_rr.y, 0.0)).xyz * sw_c);
				ROUGHNESS = mix(ROUGHNESS, rain_ripple_roughness(ROUGHNESS, sw_rr.z), sw_c);
			}
		}
	}
)";
		}
		if (wetness_from_weather && !wetness_canopy && (transparency != TRANSPARENCY_DISABLED || features[FEATURE_TRANSMISSION] || features[FEATURE_REFRACTION])) {
			// Rain on glass (rain_glass(), docs/ideas/rain.md step 7): drops and runners from the rain the pane
			// catches; their curved surfaces bend the refraction and the reflections. The path tracer refracts
			// through each drop (rain_drop_refract()). With no weather map, RainFall3D's rain (weather_rain_fallback).
			code += R"(	{
		vec3 rg_wp = (INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz;
		vec3 rg_n = normalize((INV_VIEW_MATRIX * vec4(NORMAL, 0.0)).xyz);
)";
			code += wetness_moving ? "\t\tvec3 rg_air = -rain_slipstream;\n\t\tfloat rg_wipe = clamp(rain_wipe, 0.0, 1.0);\n" : "\t\tvec3 rg_air = vec3(0.0);\n\t\tfloat rg_wipe = 0.0;\n";
			code += R"(		// The pane catches rain on its outer side; a single sheet seen from inside shows the same drops.
		vec4 rg_rain = weather_rain_rect.z > 0.0 ? weather_surface_rain(rg_wp, rg_n, rg_air) : rain_surface_catch(rg_n, weather_rain_fallback.x, 0.0, -rg_air.xz, 0.0);
		vec4 rg_back = weather_rain_rect.z > 0.0 ? weather_surface_rain(rg_wp, -rg_n, rg_air) : rain_surface_catch(-rg_n, weather_rain_fallback.x, 0.0, -rg_air.xz, 0.0);
		vec3 rg_face = rg_n;
		if (rg_back.x > rg_rain.x) {
			rg_rain = rg_back;
			rg_face = -rg_n;
		}
		rg_rain.x *= wetness_amount;
		vec3 rg_fw = fwidth(rg_wp);
		float rg_mist;
		vec4 rg = rain_glass(rg_wp, rg_face, rg_rain, TIME, rg_wipe, max(max(rg_fw.x, rg_fw.y), rg_fw.z), rg_mist);
		ROUGHNESS = mix(ROUGHNESS, max(ROUGHNESS, 0.35), rg_mist * (1.0 - rg.w));
		if (rg.w > 0.0) {
			NORMAL = normalize(NORMAL - (VIEW_MATRIX * vec4(rg.xyz * sign(dot(rg_face, rg_n)), 0.0)).xyz);
			ROUGHNESS = mix(ROUGHNESS, 0.03, rg.w);
		}
	}
)";
		}
		if (wetness_from_weather && wetness_canopy) {
			// Water beaded on a waxy leaf (rain_surface_beads(), docs/ideas/rain.md step 5): upward faces hold the
			// drops, undersides shed them. The path tracer draws the same beads at full detail (scene_raytracing_raygen.glsl;
			// a ShaderMaterial made from this code puts the footprint under #if defined(RT), as TreeGenerator's flutter).
			code += R"(	{
		vec3 bead_wp = (INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz;
		vec3 bead_n = normalize((INV_VIEW_MATRIX * vec4(NORMAL, 0.0)).xyz);
		vec3 bead_fw = fwidth(bead_wp);
		float bead_fp = max(max(bead_fw.x, bead_fw.y), bead_fw.z);
		vec4 bead = rain_surface_beads(bead_wp, bead_n, wet * smoothstep(-0.2, 0.6, bead_n.y), bead_fp);
		if (bead.w > 0.0) {
			NORMAL = normalize(NORMAL - (VIEW_MATRIX * vec4(bead.xyz, 0.0)).xyz);
			ROUGHNESS = mix(ROUGHNESS, 0.05, bead.w);
			SPECULAR = mix(SPECULAR, 0.5, bead.w);
			ALBEDO *= 1.0 - 0.5 * bead.w;
		}
	}
)";
		}
	}
	if (features[FEATURE_GROUND_DEFORM]) {
		// A film of water standing on saturated sand (Lagarde 2013's accumulated water): its surface hides the
		// sand's relief and is smooth.
		// A fresh deposit (a debris fan, mud round 13) lies over the soil in the flow's own colour, as the flow's sheet
		// draws it beyond the print field (GroundDebrisFlow3D), so the two meet with no seam.
		code += R"(	{
		vec4 gdep = ground_deposit_state((INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xz);
		ALBEDO = mix(ALBEDO, gdep.yzw, clamp(gdep.x, 0.0, 1.0));
		ROUGHNESS = mix(ROUGHNESS, 0.55, clamp(gdep.x, 0.0, 1.0));
	}
	NORMAL_MAP_DEPTH *= 1.0 - 0.85 * ground_wet.y;
	ROUGHNESS = mix(ROUGHNESS, 0.2, 0.6 * ground_wet.y);
)";
		// The salt crust round still water in a dry climate (GroundSurface3D salt_crusts), over the wet margin.
		code += "\tground_salt_apply((INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz, (INV_VIEW_MATRIX * vec4(NORMAL, 0.0)).y, length(fwidth((INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xz)), ALBEDO, ROUGHNESS);\n";
	}
	if (features[FEATURE_GROUND_DEFORM] && ground_deform_patch) {
		// The mud scan on its mud (ground_mud_detail()), under any water standing on it.
		code += R"(	{
		vec3 gmd_p = (INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz;
		float gmd_m = ground_mud_params.w > 0.5 ? ground_mud.x : 0.0;
		if (gmd_m > 0.0) {
			vec3 gmd_n = normalize((INV_VIEW_MATRIX * vec4(NORMAL, 0.0)).xyz);
			// Smooth where water stands, where the wet sheen is, and where the tyre smeared it (the fresh sheen: the
			// field's A, which scales the floor's roughness): the remoulded face has lost its lumps.
			float gmd_a = ground_d.a;
			float gmd_s = (gmd_a >= 0.0 && gmd_a <= 1.0 ? 1.0 - gmd_a : 0.0) * smoothstep(0.5, 0.85, gmd_n.y);
			ground_mud_detail(gmd_p, gmd_m, max(max(smoothstep(0.00004, 0.0008, ground_deform_water(gmd_p) - ground_mud.y), 0.85 * ground_wet.y), gmd_s), ALBEDO, ROUGHNESS, gmd_n);
			NORMAL = normalize((VIEW_MATRIX * vec4(gmd_n, 0.0)).xyz);
		}
		// The sand scans on its sand (ground_sand_detail()), smooth under standing water and the wet sheen.
		if (ground_sand_scan_params.w > 0.5 || ground_beach_scan_params.w > 0.5) {
			vec3 gsd_n = normalize((INV_VIEW_MATRIX * vec4(NORMAL, 0.0)).xyz);
			ground_sand_detail(gmd_p, ground_mud.w, max(smoothstep(0.00004, 0.0008, ground_deform_water(gmd_p) - ground_mud.y), 0.85 * ground_wet.y), ALBEDO, ROUGHNESS, gsd_n);
			NORMAL = normalize((VIEW_MATRIX * vec4(gsd_n, 0.0)).xyz);
		}
		// The tyre's smear in streaks along the rut (ground_tyre_smear()).
		float gts_m = ground_mud.x; // with or without the scan
		vec3 gts = gts_m > 0.0 ? ground_tyre_smear(gmd_p.xz, ground_d, ground_h4, (INV_VIEW_MATRIX * vec4(NORMAL, 0.0)).y, ground_fp) : vec3(0.0, 0.0, 1.0);
		if (gts.z != 1.0) { // on mud only
			ROUGHNESS = clamp(ROUGHNESS * mix(1.0, gts.z, gts_m), 0.02, 1.0);
			NORMAL = normalize(NORMAL - (VIEW_MATRIX * vec4(gts.x * gts_m, 0.0, gts.y * gts_m, 0.0)).xyz);
		}
	}
)";
	}
	if (ground_mud_clod) {
		// A clod of the ground it was thrown or turned from (GroundClods3D; docs/ideas/mud.md): the field's tint at the
		// spot it lies on (ground_deform_tint(), shifted as drying mud's rims are: crests half as dark and glossy) and
		// the mud scan over its means (ground_mud_detail()'s lines in full: a clod is all mud), mapped triplanar in
		// world space so its faces carry the same grain the ground does. The path tracer applies the same lines.
		code += R"(	{
		vec3 gc_o = MODEL_MATRIX[3].xyz;
		vec2 gc_t = ground_deform_tint(gc_o);
		vec4 gc_d = ground_deform_sample(gc_o.xz);
		float gc_reg = clamp((gc_d.a - 1.0) / 0.02, 0.0, 1.0);
		float gc_mud = max(smoothstep(0.008, 0.03, abs(gc_d.r)), smoothstep(0.03, 0.15, abs(1.0 - gc_d.b))) * (1.0 - gc_reg) * (gc_d.a >= 0.0 && gc_d.a <= 1.0 ? 1.0 - smoothstep(0.7, 0.92, gc_d.a) : 1.0);
		float gc_e = ground_deform_relief(gc_o.xz) - 0.25 * (ground_deform_relief(gc_o.xz + vec2(0.08, 0.0)) + ground_deform_relief(gc_o.xz - vec2(0.08, 0.0)) +
				ground_deform_relief(gc_o.xz + vec2(0.0, 0.08)) + ground_deform_relief(gc_o.xz - vec2(0.0, 0.08)));
		gc_t = ground_mud_rim_tint(gc_t, vec2(clamp(gc_e / 0.015, -1.0, 1.0), gc_mud));
		ALBEDO *= gc_t.x;
		ROUGHNESS = clamp(ROUGHNESS * min(gc_t.y, 1.0), 0.02, 1.0);
		if (ground_mud_params.w > 0.5) {
			vec3 gc_p = (INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz * ground_mud_params.x;
			vec3 gc_n = normalize((INV_VIEW_MATRIX * vec4(NORMAL, 0.0)).xyz);
			vec3 gc_w = pow(abs(gc_n), vec3(4.0));
			gc_w /= max(gc_w.x + gc_w.y + gc_w.z, 1e-5);
			vec3 gc_am = max(textureLod(ground_mud_albedo, vec2(0.5), 14.0).rgb, vec3(1e-3));
			ALBEDO *= (texture(ground_mud_albedo, gc_p.zy).rgb * gc_w.x + texture(ground_mud_albedo, gc_p.xz).rgb * gc_w.y + texture(ground_mud_albedo, gc_p.xy).rgb * gc_w.z) / gc_am;
			if (ground_mud_params.z > 0.0) {
				float gc_r = texture(ground_mud_roughness, gc_p.zy).g * gc_w.x + texture(ground_mud_roughness, gc_p.xz).g * gc_w.y + texture(ground_mud_roughness, gc_p.xy).g * gc_w.z;
				ROUGHNESS = clamp(ROUGHNESS * gc_r / ground_mud_params.z, 0.02, 1.0);
			}
			vec2 gc_nx = texture(ground_mud_normal, gc_p.zy).xy * 2.0 - 1.0;
			vec2 gc_ny = texture(ground_mud_normal, gc_p.xz).xy * 2.0 - 1.0;
			vec2 gc_nz = texture(ground_mud_normal, gc_p.xy).xy * 2.0 - 1.0;
			gc_n = normalize(gc_n + (vec3(0.0, gc_nx.y, gc_nx.x) * gc_w.x + vec3(gc_ny.x, 0.0, gc_ny.y) * gc_w.y + vec3(gc_nz.x, gc_nz.y, 0.0) * gc_w.z) * ground_mud_params.y);
			NORMAL = normalize((VIEW_MATRIX * vec4(gc_n, 0.0)).xyz);
		}
	}
)";
	}
	if (features[FEATURE_GROUND_DEFORM] && ground_deform_patch) {
		// Standing water in ruts and prints (mud stage 2): the patch lies on the water's level there (its
		// vertices, ground_deform_vertex()); the surface is water's, the bed under it soaked and, deeper, hidden by
		// the clay the water carries. The path tracer applies the same lines.
		code += R"(	{
		float gwd = ground_deform_water((INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz);
		if (gwd > 0.0) {
			// The mud's own lumps, the sand's ripples and grain under it (ground_mud_prepare()): the hollows fill
			// first, the crests stand out of it, and a crest just clear of the water is still soaked and glistens (the
			// capillary fringe over the water's line, some 6 mm drawn; more in clay and fine sand): the wet ring round
			// each puddle and each island.
			float gmr = ground_mud.y;
			float gring = gmr > gwd ? 1.0 - smoothstep(0.0, 0.006, gmr - gwd) : 0.0;
			gwd = max(gwd - gmr, 0.0);
			ALBEDO *= mix(1.0, 0.52, gring * (1.0 - clamp(ground_wet.x, 0.0, 1.0)));
			ROUGHNESS = mix(ROUGHNESS, 0.25, gring);
			NORMAL_MAP_DEPTH *= 1.0 - 0.5 * gring;
			vec4 gwl = ground_water_look(gwd, ground_wet.x, ground_deform_water_mud((INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz));
			ALBEDO *= gwl.x;
			ROUGHNESS = mix(ROUGHNESS, gwl.z, max(gwl.y, 0.85 * gwl.w));
			SPECULAR = mix(SPECULAR, 0.25, max(gwl.y, gwl.w));
			NORMAL_MAP_DEPTH *= 1.0 - max(gwl.y, 0.6 * gwl.w);
			ground_wet.z *= 1.0 - gwl.y;
			// Ice over it (ground_ice_look()): ice's surface (F0 0.018), white where it holds air or is cracked; no
			// ripples under it.
			vec2 gis = ground_ice_state((INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xz).xy;
			vec2 gisl = vec2(0.0);
			vec4 gil = gis.x > 0.0 ? ground_ice_look((INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xz, min(gis.x, gwd), gwd, gis.y, ground_fp, gisl) : vec4(0.0);
			gil *= gwl.y;
			gisl *= gwl.y;
			ALBEDO = mix(ALBEDO, vec3(0.8, 0.83, 0.86), gil.x);
			ROUGHNESS = mix(ROUGHNESS, gil.z, gil.y);
			SPECULAR = mix(SPECULAR, 0.22, gil.y);
			// Running water's ripples, swept downstream (ground_water_flow()).
			vec3 gwn = normalize((INV_VIEW_MATRIX * vec4(NORMAL, 0.0)).xyz);
			vec2 gfs = ground_water_flow((INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xz, gwn, gwd, TIME, ground_fp) * max(gwl.y, gwl.w) * (1.0 - gil.y) + gisl;
			// Raindrop rings on the water (rain_ripples(); none under ice); the impacts finer than the pixel roughen it.
			{
				vec3 gwp = (INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz;
				float grs = max(gwl.y, gwl.w) * (1.0 - gil.y);
				vec3 grr = grs > 0.0 ? rain_ripples(gwp.xz, TIME, weather_rainfall_at(gwp), ground_fp) : vec3(0.0);
				gfs += grr.xy * grs;
				// Footsteps and splashes in it (water_impacts_slope()).
				gfs += grs > 0.0 ? water_impacts_slope(gwp.xz, ground_fp) * grs : vec2(0.0);
				ROUGHNESS = mix(ROUGHNESS, rain_ripple_roughness(ROUGHNESS, grr.z), grs);
			}
			if (gfs != vec2(0.0)) {
				NORMAL = normalize(NORMAL - (VIEW_MATRIX * vec4(gfs.x, 0.0, gfs.y, 0.0)).xyz);
			}
		}
	}
)";
	}
	if (features[FEATURE_GROUND_DEFORM] && ground_deform_patch) {
		// Needle ice (mud round 9, ground_needle_look()): the lifted cap's clods with white needles between them,
		// then the thaw's loose crumbs, rough and matte. The mesh carries the lift itself.
		code += R"(	{
		vec3 gnp = (INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz;
		vec4 gns = ground_ice_state(gnp.xz);
		if (gns.z > 0.0 || gns.w > 0.0) {
			float gng = max(abs(dot(normalize(VIEW), NORMAL)), 0.15);
			vec2 gnsl;
			vec4 gnl = ground_needle_look(gnp.xz, gns.z, clamp(gns.w, 0.0, 1.0), ground_fp / gng, gnsl);
			ALBEDO = mix(ALBEDO * gnl.y, vec3(0.75, 0.78, 0.81), gnl.x);
			ROUGHNESS = mix(mix(ROUGHNESS, 1.0, 0.6 * gnl.z), 0.3, gnl.x);
			SPECULAR = mix(SPECULAR, 0.22, gnl.x);
			NORMAL = normalize(NORMAL - (VIEW_MATRIX * vec4(gnsl.x, 0.0, gnsl.y, 0.0)).xyz);
		}
	}
)";
	}
	if (features[FEATURE_GROUND_DEFORM] && ground_deform_patch) {
		// Desiccation cracks (mud stage 2b): the mesh carries those its spacing can (ground_deform_top()); the shading
		// takes the rest: the slopes of the walls and rims finer than the mesh, and the slots' darkness (a slot w wide
		// and d deep sees about w / (w + 2 d) of the sky). The layer still drying is dark with its water; dry, the
		// crust of fine clay is pale and matte, the cracks' walls the darker soil under it.
		code += R"(	{
		vec3 gcp = (INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz;
		vec4 gcs = ground_crack_state(gcp.xz);
		if (gcs.x > 0.0 && gcs.y > 0.0) {
			GroundCracks gc = ground_cracks(gcp.xz, gcs);
			float gcv = 1.5 * max(mix(ground_deform_rect.w, ground_deform_near_rect.w, ground_deform_near_weight(gcp.xz)), 1e-3);
			// The footprint stretched along the ground at a grazing view (the pixel's long axis there).
			float gcg = max(abs(dot(normalize(VIEW), NORMAL)), 0.15);
			vec4 gcf = ground_crack_height(gc, max(ground_fp / gcg, 1e-4));
			vec4 gcm = ground_crack_height(gc, gcv);
			vec3 gcn = normalize((INV_VIEW_MATRIX * vec4(NORMAL, 0.0)).xyz);
			gcn = normalize(gcn - vec3(gcf.y - gcm.y, 0.0, gcf.z - gcm.z));
			NORMAL = normalize((VIEW_MATRIX * vec4(gcn, 0.0)).xyz);
			float gcd = max(gc.depth.x, 1e-4);
			float gcw = max(max(gc.width.x, gc.width.y), 1e-4);
			float gcsky = gcw / (gcw + 2.0 * gcd);
			ALBEDO *= mix(1.0, 0.7 * gcsky, max(gcf.w - gcm.w, 0.0));
			ALBEDO *= mix(1.0, 0.75, gcf.w * max(gcs.w, 0.0));
		}
		float gcc = max(gcs.w, 0.0);
		vec3 gcl = ALBEDO * 1.9;
		ALBEDO = mix(ALBEDO, mix(gcl, vec3(dot(gcl, vec3(0.299, 0.587, 0.114))), 0.2), gcc);
		ROUGHNESS = mix(ROUGHNESS, 1.0, 0.5 * gcc);
		// A pool's bed (a drying layer over 9 mm: plates over 3.5 cm): its fine clay buries the soil's grain, damp or dry.
		NORMAL_MAP_DEPTH *= 1.0 - 0.8 * smoothstep(0.035, 0.05, gcs.y) * step(1e-4, abs(gcs.w) + gcs.x);
		float gcdmp = max(-gcs.w - ground_wet.x, 0.0);
		ALBEDO *= 1.0 - 0.5 * gcdmp;
		ROUGHNESS = mix(ROUGHNESS, 0.45, 0.6 * gcdmp);
	}
)";
	}
	if (features[FEATURE_GROUND_DEFORM] && ground_deform_patch) {
		// Then, on dry loose sand, the grains that mirror the sun (sand_glints), as the snow's sparkle: the facet
		// is the coat lobe on its own normal, the sand keeps its shading.
		code += R"(	{
		float gl_w = ground_wet.z * (1.0 - smoothstep(0.05, 0.3, ground_wet.x));
		vec4 gl = gl_w > 0.0 ? ground_glint((INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz, normalize((INV_VIEW_MATRIX * vec4(NORMAL, 0.0)).xyz), ground_fp) : vec4(0.0);
		gl_w *= gl.w;
		if (gl_w > 0.0) {
			vec2 nm = NORMAL_MAP.xy * 2.0 - 1.0;
			vec3 base = normalize(mix(NORMAL, TANGENT * nm.x + BINORMAL * nm.y + NORMAL * sqrt(max(0.0, 1.0 - dot(nm, nm))), NORMAL_MAP_DEPTH));
			vec3 f = normalize((VIEW_MATRIX * vec4(gl.xyz, 0.0)).xyz);
			mat3 tbf = mat3(TANGENT, BINORMAL, f);
			if (abs(determinant(tbf)) > 1e-3) {
				vec3 k = inverse(tbf) * base;
				if (k.z > 0.0) {
					k /= length(k);
					NORMAL = f;
					NORMAL_MAP = vec3(k.xy * 0.5 + 0.5, 1.0);
					NORMAL_MAP_DEPTH = 1.0;
					// Quartz F0 0.045 is 1.1 of the coat's 0.04.
					CLEARCOAT = min(1.1 * gl_w, 1.0);
					CLEARCOAT_ROUGHNESS = 0.45;
				}
			}
		}
	}
)";
	}

	if (glaze) {
		// Glaze from freezing rain, under any snow that falls on it (weather_glaze_apply()).
		code += "\t// Glaze: Enabled\n\t{\n";
		code += String("\t\tfloat glaze_fill = weather_glaze_apply(weather_rain_sample((INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz).a, ") + (features[FEATURE_WETNESS] ? "wetness_porosity" : "0.3") + ", METALLIC, ALBEDO, ROUGHNESS, SPECULAR);\n";
		if (features[FEATURE_NORMAL_MAPPING]) {
			code += "\t\tNORMAL_MAP_DEPTH *= 1.0 - glaze_fill;\n";
		}
		code += "\t}\n";
	}

	if (features[FEATURE_SNOW]) {
		// Snow cover (docs/ideas/snow.md). The path tracer applies the same lines from the same
		// inputs (scene_raytracing_raygen.glsl), so both renderers show the same snow.
		code += R"(
	// Snow: Enabled
	{
		vec3 snow_n_geo = normalize((INV_VIEW_MATRIX * vec4(NORMAL, 0.0)).xyz);
		vec3 snow_n = snow_n_geo;
)";
		if (features[FEATURE_NORMAL_MAPPING]) {
			code += R"(		vec3 snow_nm = vec3(NORMAL_MAP.xy * 2.0 - 1.0, 0.0);
		snow_nm.z = sqrt(max(0.0, 1.0 - dot(snow_nm.xy, snow_nm.xy)));
		snow_n = normalize((INV_VIEW_MATRIX * vec4(normalize(mix(NORMAL, TANGENT * snow_nm.x + BINORMAL * snow_nm.y + NORMAL * snow_nm.z, NORMAL_MAP_DEPTH)), 0.0)).xyz);
)";
		}
		code += R"(		// (cover share, albedo, melt water, 1 where a pack answers)
		vec4 snow_s = vec4(snow_amount, 0.85, 0.0, 1.0);
)";
		if (snow_from_weather) {
			code += R"(		snow_s = snow_cover_at((INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz);
		snow_s.x *= snow_amount;
)";
		}
		if (snow_on_body) {
			// A tracked body's own load (Niu and Yang 2007 cover from its depth and density), else the cover above, or
			// none when the body's snow does not come from the weather.
			code += R"(		if (snow_body.w > 0.5) {
			snow_s = vec4(snow_amount * tanh(max(snow_body.x, 0.0) / (0.025 * max((snow_body.w - 1.0) * 10.0, 0.5))), snow_body.y, clamp(snow_body.z, 0.0, 1.0), 1.0);
		})";
			code += snow_from_weather ? "\n" : R"( else {
			snow_s.x = 0.0;
		}
)";
		}
		code += R"(		float snow = snow_cover_weight(snow_s.x, snow_max_slope, snow_n_geo, snow_n);
		float snow_wet = snow_s.z;
		float snow_specular = SPECULAR;
		snow_cover_apply(snow, snow_s.y, snow_wet, ALBEDO, ROUGHNESS, METALLIC, snow_specular);
		SPECULAR = snow_specular;
)";
		if (features[FEATURE_NORMAL_MAPPING]) {
			code += "\t\tNORMAL_MAP = mix(NORMAL_MAP, vec3(0.5, 0.5, 1.0), snow);\n";
		}
		code += R"(		float snow_pix = 2.0 / (abs(PROJECTION_MATRIX[1][1]) * VIEWPORT_SIZE.y);
		float snow_fp = PROJECTION_MATRIX[3][3] != 0.0 ? snow_pix : length(VERTEX) * snow_pix;
		snow_glint_apply_specular((INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz, snow_n_geo, snow_fp, snow, snow_wet, VIEW_MATRIX, TANGENT, BINORMAL, NORMAL, NORMAL_MAP, NORMAL_MAP_DEPTH, CLEARCOAT, CLEARCOAT_ROUGHNESS, ROUGHNESS, SPECULAR_NORMAL);
	}
)";
	}

	if (features[FEATURE_MUD]) {
		// Mud on a vehicle's body (docs/ideas/mud.md, stage 3b). The path tracer applies the same lines from the same
		// instance uniforms (scene_raytracing_raygen.glsl).
		code += R"(
	// Mud: Enabled
	{
		float vmud_pix = 2.0 / (abs(PROJECTION_MATRIX[1][1]) * VIEWPORT_SIZE.y);
		float vmud_fp = PROJECTION_MATRIX[3][3] != 0.0 ? vmud_pix : length(VERTEX) * vmud_pix;
		vec2 vmud_tone;
		vec4 vmud = vmud_at((INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz, vmud_fp, mud_frame0, mud_frame1, mud_frame2, mud_wheel0, mud_wheel1, mud_wheel2, mud_wheel3, mud_fill, mud_spray, mud_body, mud_splat, vmud_tone);
		if (vmud.x > 0.0) {
			float vmud_specular = SPECULAR;
			vmud_apply(vmud.x, vmud_tone, mud_color.rgb, mud_body.z, ALBEDO, ROUGHNESS, METALLIC, vmud_specular);
			SPECULAR = vmud_specular;
			vec3 vmud_g = (VIEW_MATRIX * vec4(vmud.yzw, 0.0)).xyz;
			NORMAL = normalize(NORMAL - (vmud_g - dot(vmud_g, NORMAL) * NORMAL));
)";
		if (features[FEATURE_NORMAL_MAPPING]) {
			code += "\t\t\tNORMAL_MAP = mix(NORMAL_MAP, vec3(0.5, 0.5, 1.0), vmud.x);\n";
		}
		code += "\t\t}\n\t}\n";
	}

	bool streaming_enabled = false;
#ifdef MODULE_TEXTURE_STREAMING_ENABLED
	streaming_enabled = GLOBAL_GET_CACHED(bool, "rendering/textures/streaming/enabled");
#endif
	if (streaming_enabled && flags[FLAG_UV1_USE_TRIPLANAR]) {
		code += R"(
	// Write triplanar UV to UV for texture streaming feedback.
	// Pick the UV projection of the dominant triplanar axis.
	if (uv1_power_normal.x >= uv1_power_normal.y && uv1_power_normal.x >= uv1_power_normal.z) {
		STREAMING_UV = uv1_triplanar_pos.zy * vec2(-1.0, 1.0);
	} else if (uv1_power_normal.y >= uv1_power_normal.z) {
		STREAMING_UV = uv1_triplanar_pos.xz;
	} else {
		STREAMING_UV = uv1_triplanar_pos.xy;
	}
)";
	}

	if (lit_by_water) {
		code += R"(
	// Water Light: Enabled
	EMISSION += water_light((INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz, normalize((INV_VIEW_MATRIX * vec4(NORMAL, 0.0)).xyz)) * ALBEDO * (1.0 - METALLIC);
)";
	}

	code += "}\n";

	// We must create the shader outside the shader_map_mutex to avoid potential deadlocks with
	// other tasks in the WorkerThreadPool simultaneously creating materials, which
	// may also hold the shared shader_map_mutex lock.
	RID new_shader = RS::get_singleton()->shader_create_from_code(code);
	RS::get_singleton()->shader_set_builtin_standard_3d(new_shader, true);

	MutexLock lock(shader_map_mutex);

	ShaderData *v = shader_map.getptr(mk);
	if (unlikely(v)) {
		// We raced and managed to create the same key concurrently, so we'll free the shader we just created,
		// given we know it isn't used, and use the winner.
		RS::get_singleton()->free_rid(new_shader);
	} else {
		ShaderData shader_data;
		shader_data.shader = new_shader;
		// ShaderData will be inserted with a users count of 0, but we
		// increment unconditionally outside this if block, whilst still under lock.
		v = &shader_map.insert(mk, shader_data)->value;
	}

	shader_rid = v->shader;
	v->users++;

	if (_get_material().is_valid()) {
		RS::get_singleton()->material_set_shader(_get_material(), shader_rid);
	}
}

void BaseMaterial3D::_check_material_rid() {
	MutexLock lock(material_rid_mutex);
	if (_get_material().is_null()) {
		RID next_pass_rid;
		if (get_next_pass().is_valid()) {
			next_pass_rid = get_next_pass()->get_rid();
		}

		_set_material(RS::get_singleton()->material_create_from_shader(next_pass_rid, get_render_priority(), shader_rid));

		for (KeyValue<StringName, Variant> param : pending_params) {
			RS::get_singleton()->material_set_param(_get_material(), param.key, param.value);
		}

		pending_params.clear();
	}
}

void BaseMaterial3D::flush_changes() {
	SelfList<BaseMaterial3D>::List copy;
	{
		MutexLock lock(material_mutex);
		while (SelfList<BaseMaterial3D> *E = dirty_materials.first()) {
			dirty_materials.remove(E);
			copy.add(E);
		}
	}

	while (SelfList<BaseMaterial3D> *E = copy.first()) {
		E->self()->_update_shader();
		copy.remove(E);
	}
}

void BaseMaterial3D::_queue_shader_change() {
	if (!_is_initialized()) {
		return;
	}

	MutexLock lock(material_mutex);

	if (!element.in_list()) {
		dirty_materials.add(&element);
	}
}

void BaseMaterial3D::_material_set_param(const StringName &p_name, const Variant &p_value) {
	if (_get_material().is_valid()) {
		RS::get_singleton()->material_set_param(_get_material(), p_name, p_value);
	} else {
		pending_params[p_name] = p_value;
	}
}

void BaseMaterial3D::set_albedo(const Color &p_albedo) {
	albedo = p_albedo;
	_material_set_param(shader_names->albedo, p_albedo);
}

Color BaseMaterial3D::get_albedo() const {
	return albedo;
}

void BaseMaterial3D::set_specular(float p_specular) {
	specular = p_specular;
	_material_set_param(shader_names->specular, p_specular);
}

float BaseMaterial3D::get_specular() const {
	return specular;
}

void BaseMaterial3D::set_roughness(float p_roughness) {
	roughness = p_roughness;
	_material_set_param(shader_names->roughness, p_roughness);
}

float BaseMaterial3D::get_roughness() const {
	return roughness;
}

void BaseMaterial3D::set_metallic(float p_metallic) {
	metallic = p_metallic;
	_material_set_param(shader_names->metallic, p_metallic);
}

float BaseMaterial3D::get_metallic() const {
	return metallic;
}

void BaseMaterial3D::set_emission(const Color &p_emission) {
	emission = p_emission;
	_material_set_param(shader_names->emission, p_emission);
}

Color BaseMaterial3D::get_emission() const {
	return emission;
}

void BaseMaterial3D::set_emission_energy_multiplier(float p_emission_energy_multiplier) {
	emission_energy_multiplier = p_emission_energy_multiplier;

	if (GLOBAL_GET_CACHED(bool, "rendering/lights_and_shadows/use_physical_light_units")) {
		_material_set_param(shader_names->emission_energy, p_emission_energy_multiplier * emission_intensity);
	} else {
		_material_set_param(shader_names->emission_energy, p_emission_energy_multiplier);
	}
}

float BaseMaterial3D::get_emission_energy_multiplier() const {
	return emission_energy_multiplier;
}

void BaseMaterial3D::set_emission_intensity(float p_emission_intensity) {
	ERR_FAIL_COND_EDMSG(!GLOBAL_GET_CACHED(bool, "rendering/lights_and_shadows/use_physical_light_units"), "Cannot set material emission intensity when Physical Light Units disabled.");
	emission_intensity = p_emission_intensity;
	_material_set_param(shader_names->emission_energy, emission_energy_multiplier * emission_intensity);
}

float BaseMaterial3D::get_emission_intensity() const {
	return emission_intensity;
}

void BaseMaterial3D::set_emission_indirect_energy(float p_emission_indirect_energy) {
	emission_indirect_energy = p_emission_indirect_energy;
	_material_set_param(shader_names->emission_indirect_energy, p_emission_indirect_energy);
}

float BaseMaterial3D::get_emission_indirect_energy() const {
	return emission_indirect_energy;
}

void BaseMaterial3D::set_normal_scale(float p_normal_scale) {
	normal_scale = p_normal_scale;
	_material_set_param(shader_names->normal_scale, p_normal_scale);
}

float BaseMaterial3D::get_normal_scale() const {
	return normal_scale;
}

void BaseMaterial3D::set_rim(float p_rim) {
	rim = p_rim;
	_material_set_param(shader_names->rim, p_rim);
}

float BaseMaterial3D::get_rim() const {
	return rim;
}

void BaseMaterial3D::set_rim_tint(float p_rim_tint) {
	rim_tint = p_rim_tint;
	_material_set_param(shader_names->rim_tint, p_rim_tint);
}

float BaseMaterial3D::get_rim_tint() const {
	return rim_tint;
}

void BaseMaterial3D::set_ao_light_affect(float p_ao_light_affect) {
	ao_light_affect = p_ao_light_affect;
	_material_set_param(shader_names->ao_light_affect, p_ao_light_affect);
}

float BaseMaterial3D::get_ao_light_affect() const {
	return ao_light_affect;
}

void BaseMaterial3D::set_clearcoat(float p_clearcoat) {
	clearcoat = p_clearcoat;
	_material_set_param(shader_names->clearcoat, p_clearcoat);
}

float BaseMaterial3D::get_clearcoat() const {
	return clearcoat;
}

void BaseMaterial3D::set_clearcoat_roughness(float p_clearcoat_roughness) {
	clearcoat_roughness = p_clearcoat_roughness;
	_material_set_param(shader_names->clearcoat_roughness, p_clearcoat_roughness);
}

float BaseMaterial3D::get_clearcoat_roughness() const {
	return clearcoat_roughness;
}

void BaseMaterial3D::set_anisotropy(float p_anisotropy) {
	anisotropy = p_anisotropy;
	_material_set_param(shader_names->anisotropy, p_anisotropy);
}

float BaseMaterial3D::get_anisotropy() const {
	return anisotropy;
}

void BaseMaterial3D::set_heightmap_scale(float p_heightmap_scale) {
	heightmap_scale = p_heightmap_scale;
	_material_set_param(shader_names->heightmap_scale, p_heightmap_scale);
}

float BaseMaterial3D::get_heightmap_scale() const {
	return heightmap_scale;
}

void BaseMaterial3D::set_subsurface_scattering_strength(float p_subsurface_scattering_strength) {
	subsurface_scattering_strength = p_subsurface_scattering_strength;
	_material_set_param(shader_names->subsurface_scattering_strength, subsurface_scattering_strength);
}

float BaseMaterial3D::get_subsurface_scattering_strength() const {
	return subsurface_scattering_strength;
}

void BaseMaterial3D::set_transmittance_color(const Color &p_color) {
	transmittance_color = p_color;
	_material_set_param(shader_names->transmittance_color, p_color);
}

Color BaseMaterial3D::get_transmittance_color() const {
	return transmittance_color;
}

void BaseMaterial3D::set_transmittance_depth(float p_depth) {
	transmittance_depth = p_depth;
	_material_set_param(shader_names->transmittance_depth, p_depth);
}

float BaseMaterial3D::get_transmittance_depth() const {
	return transmittance_depth;
}

void BaseMaterial3D::set_transmittance_boost(float p_boost) {
	transmittance_boost = p_boost;
	_material_set_param(shader_names->transmittance_boost, p_boost);
}

float BaseMaterial3D::get_transmittance_boost() const {
	return transmittance_boost;
}

void BaseMaterial3D::set_backlight(const Color &p_backlight) {
	backlight = p_backlight;
	_material_set_param(shader_names->backlight, backlight);
}

Color BaseMaterial3D::get_backlight() const {
	return backlight;
}

void BaseMaterial3D::set_refraction(float p_refraction) {
	refraction = p_refraction;
	_material_set_param(shader_names->refraction, refraction);
}

float BaseMaterial3D::get_refraction() const {
	return refraction;
}

void BaseMaterial3D::set_transmission(float p_transmission) {
	transmission = p_transmission;
	_material_set_param(shader_names->transmission, transmission);
}

float BaseMaterial3D::get_transmission() const {
	return transmission;
}

void BaseMaterial3D::set_transmission_thin_walled(bool p_thin_walled) {
	transmission_thin_walled = p_thin_walled;
	_queue_shader_change();
	notify_property_list_changed();
}

bool BaseMaterial3D::is_transmission_thin_walled() const {
	return transmission_thin_walled;
}

void BaseMaterial3D::set_transmission_ior(float p_ior) {
	transmission_ior = CLAMP(p_ior, 1.0f, 3.0f);
	_material_set_param(shader_names->transmission_ior, transmission_ior);
}

float BaseMaterial3D::get_transmission_ior() const {
	return transmission_ior;
}

void BaseMaterial3D::set_transmission_attenuation_color(const Color &p_color) {
	transmission_attenuation_color = p_color;
	_material_set_param(shader_names->transmission_attenuation_color, transmission_attenuation_color);
}

Color BaseMaterial3D::get_transmission_attenuation_color() const {
	return transmission_attenuation_color;
}

void BaseMaterial3D::set_transmission_attenuation_distance(float p_distance) {
	transmission_attenuation_distance = MAX(p_distance, 0.0f);
	_material_set_param(shader_names->transmission_attenuation_distance, transmission_attenuation_distance);
}

float BaseMaterial3D::get_transmission_attenuation_distance() const {
	return transmission_attenuation_distance;
}

void BaseMaterial3D::set_transmission_thickness(float p_thickness) {
	transmission_thickness = MAX(p_thickness, 0.0f);
	_material_set_param(shader_names->transmission_thickness, transmission_thickness);
}

float BaseMaterial3D::get_transmission_thickness() const {
	return transmission_thickness;
}

void BaseMaterial3D::set_transmission_scatter_strength(float p_strength) {
	transmission_scatter_strength = CLAMP(p_strength, 0.0f, 1.0f);
	_material_set_param(shader_names->transmission_scatter_strength, transmission_scatter_strength);
}

float BaseMaterial3D::get_transmission_scatter_strength() const {
	return transmission_scatter_strength;
}

void BaseMaterial3D::set_hair_color_mode(HairColorMode p_mode) {
	ERR_FAIL_INDEX(p_mode, HAIR_COLOR_MAX);
	hair_color_mode = p_mode;
	_queue_shader_change();
	notify_property_list_changed();
}

BaseMaterial3D::HairColorMode BaseMaterial3D::get_hair_color_mode() const {
	return hair_color_mode;
}

void BaseMaterial3D::set_hair_melanin(float p_melanin) {
	hair_melanin = CLAMP(p_melanin, 0.0f, 1.0f);
	_material_set_param(shader_names->hair_melanin, hair_melanin);
}

float BaseMaterial3D::get_hair_melanin() const {
	return hair_melanin;
}

void BaseMaterial3D::set_hair_melanin_redness(float p_redness) {
	hair_melanin_redness = CLAMP(p_redness, 0.0f, 1.0f);
	_material_set_param(shader_names->hair_melanin_redness, hair_melanin_redness);
}

float BaseMaterial3D::get_hair_melanin_redness() const {
	return hair_melanin_redness;
}

void BaseMaterial3D::set_hair_roughness(float p_roughness) {
	hair_roughness = CLAMP(p_roughness, 0.0f, 1.0f);
	_material_set_param(shader_names->hair_roughness, hair_roughness);
}

float BaseMaterial3D::get_hair_roughness() const {
	return hair_roughness;
}

void BaseMaterial3D::set_hair_radial_roughness(float p_roughness) {
	hair_radial_roughness = CLAMP(p_roughness, 0.0f, 1.0f);
	_material_set_param(shader_names->hair_radial_roughness, hair_radial_roughness);
}

float BaseMaterial3D::get_hair_radial_roughness() const {
	return hair_radial_roughness;
}

void BaseMaterial3D::set_hair_cuticle_tilt(float p_degrees) {
	hair_cuticle_tilt = CLAMP(p_degrees, -10.0f, 10.0f);
	_material_set_param(shader_names->hair_cuticle_tilt, hair_cuticle_tilt);
}

float BaseMaterial3D::get_hair_cuticle_tilt() const {
	return hair_cuticle_tilt;
}

void BaseMaterial3D::set_hair_direction(HairDirection p_direction) {
	ERR_FAIL_INDEX(p_direction, HAIR_DIRECTION_MAX);
	hair_direction = p_direction;
	_queue_shader_change();
	notify_property_list_changed();
}

BaseMaterial3D::HairDirection BaseMaterial3D::get_hair_direction() const {
	return hair_direction;
}

void BaseMaterial3D::set_hair_crown(const Vector3 &p_crown) {
	hair_crown = p_crown;
	_material_set_param(shader_names->hair_crown, hair_crown);
}

Vector3 BaseMaterial3D::get_hair_crown() const {
	return hair_crown;
}

void BaseMaterial3D::set_hair_cards(bool p_cards) {
	hair_cards = p_cards;
	_queue_shader_change();
}

bool BaseMaterial3D::is_hair_cards() const {
	return hair_cards;
}

void BaseMaterial3D::set_transmission_scatter_color(const Color &p_color) {
	transmission_scatter_color = p_color;
	_material_set_param(shader_names->transmission_scatter_color, transmission_scatter_color);
}

Color BaseMaterial3D::get_transmission_scatter_color() const {
	return transmission_scatter_color;
}

void BaseMaterial3D::set_transmission_scatter_anisotropy(float p_anisotropy) {
	transmission_scatter_anisotropy = CLAMP(p_anisotropy, -0.99f, 0.99f);
	_material_set_param(shader_names->transmission_scatter_anisotropy, transmission_scatter_anisotropy);
}

float BaseMaterial3D::get_transmission_scatter_anisotropy() const {
	return transmission_scatter_anisotropy;
}

void BaseMaterial3D::set_detail_uv(DetailUV p_detail_uv) {
	if (detail_uv == p_detail_uv) {
		return;
	}

	detail_uv = p_detail_uv;
	_queue_shader_change();
}

BaseMaterial3D::DetailUV BaseMaterial3D::get_detail_uv() const {
	return detail_uv;
}

void BaseMaterial3D::set_blend_mode(BlendMode p_mode) {
	if (blend_mode == p_mode) {
		return;
	}

	blend_mode = p_mode;
	_queue_shader_change();
}

BaseMaterial3D::BlendMode BaseMaterial3D::get_blend_mode() const {
	return blend_mode;
}

void BaseMaterial3D::set_detail_blend_mode(BlendMode p_mode) {
	detail_blend_mode = p_mode;
	_queue_shader_change();
}

BaseMaterial3D::BlendMode BaseMaterial3D::get_detail_blend_mode() const {
	return detail_blend_mode;
}

void BaseMaterial3D::set_transparency(Transparency p_transparency) {
	if (transparency == p_transparency) {
		return;
	}

	transparency = p_transparency;
	_queue_shader_change();
	notify_property_list_changed();
}

BaseMaterial3D::Transparency BaseMaterial3D::get_transparency() const {
	return transparency;
}

void BaseMaterial3D::set_alpha_antialiasing(AlphaAntiAliasing p_alpha_aa) {
	if (alpha_antialiasing_mode == p_alpha_aa) {
		return;
	}

	alpha_antialiasing_mode = p_alpha_aa;
	_queue_shader_change();
	notify_property_list_changed();
}

BaseMaterial3D::AlphaAntiAliasing BaseMaterial3D::get_alpha_antialiasing() const {
	return alpha_antialiasing_mode;
}

void BaseMaterial3D::set_shading_mode(ShadingMode p_shading_mode) {
	if (shading_mode == p_shading_mode) {
		return;
	}

	shading_mode = p_shading_mode;
	_queue_shader_change();
	notify_property_list_changed();
}

BaseMaterial3D::ShadingMode BaseMaterial3D::get_shading_mode() const {
	return shading_mode;
}

void BaseMaterial3D::set_depth_draw_mode(DepthDrawMode p_mode) {
	if (depth_draw_mode == p_mode) {
		return;
	}

	depth_draw_mode = p_mode;
	_queue_shader_change();
}

BaseMaterial3D::DepthDrawMode BaseMaterial3D::get_depth_draw_mode() const {
	return depth_draw_mode;
}

void BaseMaterial3D::set_depth_test(DepthTest p_func) {
	if (depth_test == p_func) {
		return;
	}

	depth_test = p_func;
	_queue_shader_change();
}

BaseMaterial3D::DepthTest BaseMaterial3D::get_depth_test() const {
	return depth_test;
}

void BaseMaterial3D::set_cull_mode(CullMode p_mode) {
	if (cull_mode == p_mode) {
		return;
	}

	cull_mode = p_mode;
	_queue_shader_change();
}

BaseMaterial3D::CullMode BaseMaterial3D::get_cull_mode() const {
	return cull_mode;
}

void BaseMaterial3D::set_diffuse_mode(DiffuseMode p_mode) {
	if (diffuse_mode == p_mode) {
		return;
	}

	diffuse_mode = p_mode;
	_queue_shader_change();
}

BaseMaterial3D::DiffuseMode BaseMaterial3D::get_diffuse_mode() const {
	return diffuse_mode;
}

void BaseMaterial3D::set_specular_mode(SpecularMode p_mode) {
	if (specular_mode == p_mode) {
		return;
	}

	specular_mode = p_mode;
	_queue_shader_change();
}

BaseMaterial3D::SpecularMode BaseMaterial3D::get_specular_mode() const {
	return specular_mode;
}

void BaseMaterial3D::set_flag(Flags p_flag, bool p_enabled) {
	ERR_FAIL_INDEX(p_flag, FLAG_MAX);

	if (flags[p_flag] == p_enabled) {
		return;
	}

	flags[p_flag] = p_enabled;

	if (
			p_flag == FLAG_USE_SHADOW_TO_OPACITY ||
			p_flag == FLAG_USE_TEXTURE_REPEAT ||
			p_flag == FLAG_SUBSURFACE_MODE_SKIN ||
			p_flag == FLAG_USE_POINT_SIZE ||
			p_flag == FLAG_UV1_USE_TRIPLANAR ||
			p_flag == FLAG_UV2_USE_TRIPLANAR ||
			p_flag == FLAG_USE_Z_CLIP_SCALE ||
			p_flag == FLAG_USE_FOV_OVERRIDE ||
			p_flag == FLAG_DISABLE_DEPTH_TEST) {
		notify_property_list_changed();
	}

	if (p_flag == FLAG_PARTICLE_TRAILS_MODE) {
		update_configuration_warning();
	}

	_queue_shader_change();
}

bool BaseMaterial3D::get_flag(Flags p_flag) const {
	ERR_FAIL_INDEX_V(p_flag, FLAG_MAX, false);
	return flags[p_flag];
}

void BaseMaterial3D::set_feature(Feature p_feature, bool p_enabled) {
	ERR_FAIL_INDEX(p_feature, FEATURE_MAX);
	if (features[p_feature] == p_enabled) {
		return;
	}

	features[p_feature] = p_enabled;
	_queue_shader_change();
}

bool BaseMaterial3D::get_feature(Feature p_feature) const {
	ERR_FAIL_INDEX_V(p_feature, FEATURE_MAX, false);
	return features[p_feature];
}

void BaseMaterial3D::set_texture(TextureParam p_param, const Ref<Texture2D> &p_texture) {
	ERR_FAIL_INDEX(p_param, TEXTURE_MAX);

	textures[p_param] = p_texture;
	Variant rid = p_texture.is_valid() ? Variant(p_texture->get_rid()) : Variant();
	_material_set_param(shader_names->texture_names[p_param], rid);

	if (p_texture.is_valid() && p_param == TEXTURE_ALBEDO) {
		_material_set_param(shader_names->albedo_texture_size, Vector2i(p_texture->get_width(), p_texture->get_height()));
	}

	notify_property_list_changed();
	_queue_shader_change();
}

Ref<Texture2D> BaseMaterial3D::get_texture(TextureParam p_param) const {
	ERR_FAIL_INDEX_V(p_param, TEXTURE_MAX, Ref<Texture2D>());
	return textures[p_param];
}

Ref<Texture2D> BaseMaterial3D::get_texture_by_name(const StringName &p_name) const {
	for (int i = 0; i < (int)BaseMaterial3D::TEXTURE_MAX; i++) {
		TextureParam param = TextureParam(i);
		if (p_name == shader_names->texture_names[param]) {
			return textures[param];
		}
	}
	return Ref<Texture2D>();
}

void BaseMaterial3D::set_texture_filter(TextureFilter p_filter) {
	texture_filter = p_filter;
	_queue_shader_change();
}

BaseMaterial3D::TextureFilter BaseMaterial3D::get_texture_filter() const {
	return texture_filter;
}

void BaseMaterial3D::_validate_property(PropertyInfo &p_property) const {
	if (p_property.name == "emission_intensity" && !GLOBAL_GET_CACHED(bool, "rendering/lights_and_shadows/use_physical_light_units")) {
		p_property.usage = PROPERTY_USAGE_NONE;
	}

	if (p_property.name.begins_with("particles_anim_") && billboard_mode != BILLBOARD_PARTICLES) {
		p_property.usage = PROPERTY_USAGE_NONE;
	}

	if (Engine::get_singleton()->is_editor_hint()) {
		if (p_property.name == "billboard_keep_scale" && billboard_mode == BILLBOARD_DISABLED) {
			p_property.usage = PROPERTY_USAGE_NO_EDITOR;
		}

		if (p_property.name == "grow_amount" && !grow_enabled) {
			p_property.usage = PROPERTY_USAGE_NO_EDITOR;
		}

		if (p_property.name == "point_size" && !flags[FLAG_USE_POINT_SIZE]) {
			p_property.usage = PROPERTY_USAGE_NO_EDITOR;
		}

		if ((p_property.name == "transmission_ior" || p_property.name == "transmission_attenuation_color" || p_property.name == "transmission_attenuation_distance" || p_property.name == "transmission_thickness" ||
					p_property.name == "transmission_scatter_strength" || p_property.name == "transmission_scatter_color" || p_property.name == "transmission_scatter_anisotropy") &&
				transmission_thin_walled) {
			p_property.usage = PROPERTY_USAGE_NO_EDITOR;
		}

		if ((p_property.name == "hair_melanin" || p_property.name == "hair_melanin_redness") && hair_color_mode != HAIR_COLOR_MELANIN) {
			p_property.usage = PROPERTY_USAGE_NO_EDITOR;
		}

		if (p_property.name == "hair_crown" && hair_direction != HAIR_DIRECTION_CROWN) {
			p_property.usage = PROPERTY_USAGE_NO_EDITOR;
		}

		if (p_property.name == "hair_cards" && hair_direction == HAIR_DIRECTION_STRANDS) {
			p_property.usage = PROPERTY_USAGE_NO_EDITOR; // Strands always let light through.
		}

		if (p_property.name == "proximity_fade_distance" && !proximity_fade_enabled) {
			p_property.usage = PROPERTY_USAGE_NO_EDITOR;
		}

		if (p_property.name == "msdf_pixel_range" && !flags[FLAG_ALBEDO_TEXTURE_MSDF]) {
			p_property.usage = PROPERTY_USAGE_NO_EDITOR;
		}

		if (p_property.name == "msdf_outline_size" && !flags[FLAG_ALBEDO_TEXTURE_MSDF]) {
			p_property.usage = PROPERTY_USAGE_NO_EDITOR;
		}

		if ((p_property.name == "distance_fade_max_distance" || p_property.name == "distance_fade_min_distance") && distance_fade == DISTANCE_FADE_DISABLED) {
			p_property.usage = PROPERTY_USAGE_NO_EDITOR;
		}

		if ((p_property.name == "uv1_triplanar_sharpness" || p_property.name == "uv1_world_triplanar") && !flags[FLAG_UV1_USE_TRIPLANAR]) {
			p_property.usage = PROPERTY_USAGE_NO_EDITOR;
		}

		if ((p_property.name == "uv2_triplanar_sharpness" || p_property.name == "uv2_world_triplanar") && !flags[FLAG_UV2_USE_TRIPLANAR]) {
			p_property.usage = PROPERTY_USAGE_NO_EDITOR;
		}

		if (p_property.name == "z_clip_scale" && !flags[FLAG_USE_Z_CLIP_SCALE]) {
			p_property.usage = PROPERTY_USAGE_NO_EDITOR;
		}

		if (p_property.name == "fov_override" && !flags[FLAG_USE_FOV_OVERRIDE]) {
			p_property.usage = PROPERTY_USAGE_NO_EDITOR;
		}
	}

	// you can only enable anti-aliasing (in materials) on alpha scissor and alpha hash
	const bool can_select_aa = (transparency == TRANSPARENCY_ALPHA_SCISSOR || transparency == TRANSPARENCY_ALPHA_HASH);
	// alpha anti aliasiasing is only enabled when you can select aa
	const bool alpha_aa_enabled = (alpha_antialiasing_mode != ALPHA_ANTIALIASING_OFF) && can_select_aa;

	// alpha scissor slider isn't needed when alpha antialiasing is enabled
	if (p_property.name == "alpha_scissor_threshold" && transparency != TRANSPARENCY_ALPHA_SCISSOR) {
		p_property.usage = PROPERTY_USAGE_NONE;
	}

	// alpha hash scale slider is only needed if transparency is alpha hash
	if (p_property.name == "alpha_hash_scale" && transparency != TRANSPARENCY_ALPHA_HASH) {
		p_property.usage = PROPERTY_USAGE_NONE;
	}

	if (p_property.name == "alpha_antialiasing_mode" && !can_select_aa) {
		p_property.usage = PROPERTY_USAGE_NONE;
	}

	// we can't choose an antialiasing mode if alpha isn't possible
	if (p_property.name == "alpha_antialiasing_edge" && !alpha_aa_enabled) {
		p_property.usage = PROPERTY_USAGE_NONE;
	}

	if (p_property.name == "blend_mode" && alpha_aa_enabled) {
		p_property.usage = PROPERTY_USAGE_NONE;
	}

	if ((p_property.name == "heightmap_min_layers" || p_property.name == "heightmap_max_layers") && !deep_parallax) {
		p_property.usage = PROPERTY_USAGE_NONE;
	}

	if (Engine::get_singleton()->is_editor_hint()) {
		if (p_property.name == "depth_test" && flags[FLAG_DISABLE_DEPTH_TEST]) {
			p_property.usage = PROPERTY_USAGE_NO_EDITOR;
		}

		if (p_property.name == "stencil_reference" && stencil_mode == STENCIL_MODE_DISABLED) {
			p_property.usage = PROPERTY_USAGE_NO_EDITOR;
		}

		if ((p_property.name == "stencil_flags" || p_property.name == "stencil_compare") && stencil_mode != STENCIL_MODE_CUSTOM) {
			p_property.usage = PROPERTY_USAGE_NO_EDITOR;
		}

		if (p_property.name == "stencil_color" && stencil_mode != STENCIL_MODE_OUTLINE && stencil_mode != STENCIL_MODE_XRAY) {
			p_property.usage = PROPERTY_USAGE_NO_EDITOR;
		}

		if (p_property.name == "stencil_outline_thickness" && stencil_mode != STENCIL_MODE_OUTLINE) {
			p_property.usage = PROPERTY_USAGE_NO_EDITOR;
		}
	}

	if (flags[FLAG_SUBSURFACE_MODE_SKIN] && (p_property.name == "subsurf_scatter_transmittance_color" || p_property.name == "subsurf_scatter_transmittance_texture")) {
		p_property.usage = PROPERTY_USAGE_NONE;
	}

	if (orm) {
		if (p_property.name == "shading_mode") {
			// Vertex not supported in ORM mode, since no individual roughness.
			p_property.hint_string = "Unshaded,Per-Pixel";
		}
		if (p_property.name.begins_with("roughness") || p_property.name.begins_with("metallic") || p_property.name.begins_with("ao_texture")) {
			p_property.usage = PROPERTY_USAGE_NONE;
		}

	} else {
		if (p_property.name == "orm_texture") {
			p_property.usage = PROPERTY_USAGE_NONE;
		}
	}

	if (shading_mode != SHADING_MODE_PER_PIXEL) {
		if (shading_mode != SHADING_MODE_PER_VERTEX) {
			//these may still work per vertex
			if (p_property.name.begins_with("ao")) {
				p_property.usage = PROPERTY_USAGE_NONE;
			}
			if (p_property.name.begins_with("emission")) {
				p_property.usage = PROPERTY_USAGE_NONE;
			}

			if (p_property.name.begins_with("metallic")) {
				p_property.usage = PROPERTY_USAGE_NONE;
			}
			if (p_property.name.begins_with("rim")) {
				p_property.usage = PROPERTY_USAGE_NONE;
			}

			if (p_property.name.begins_with("roughness")) {
				p_property.usage = PROPERTY_USAGE_NONE;
			}

			if (p_property.name.begins_with("subsurf_scatter")) {
				p_property.usage = PROPERTY_USAGE_NONE;
			}
		}

		//these definitely only need per pixel
		if (p_property.name.begins_with("anisotropy")) {
			p_property.usage = PROPERTY_USAGE_NONE;
		}

		if (p_property.name.begins_with("clearcoat")) {
			p_property.usage = PROPERTY_USAGE_NONE;
		}

		if (p_property.name.begins_with("normal")) {
			p_property.usage = PROPERTY_USAGE_NONE;
		}

		if (p_property.name.begins_with("bent_normal")) {
			p_property.usage = PROPERTY_USAGE_NONE;
		}

		if (p_property.name.begins_with("backlight")) {
			p_property.usage = PROPERTY_USAGE_NONE;
		}

		if (p_property.name.begins_with("transmittance")) {
			p_property.usage = PROPERTY_USAGE_NONE;
		}
	}
}

void BaseMaterial3D::set_point_size(float p_point_size) {
	point_size = p_point_size;
	_material_set_param(shader_names->point_size, p_point_size);
}

float BaseMaterial3D::get_point_size() const {
	return point_size;
}

void BaseMaterial3D::set_uv1_scale(const Vector3 &p_scale) {
	uv1_scale = p_scale;
	_material_set_param(shader_names->uv1_scale, p_scale);
}

Vector3 BaseMaterial3D::get_uv1_scale() const {
	return uv1_scale;
}

void BaseMaterial3D::set_uv1_offset(const Vector3 &p_offset) {
	uv1_offset = p_offset;
	_material_set_param(shader_names->uv1_offset, p_offset);
}

Vector3 BaseMaterial3D::get_uv1_offset() const {
	return uv1_offset;
}

void BaseMaterial3D::set_uv1_triplanar_blend_sharpness(float p_sharpness) {
	// Negative values or values higher than 150 can result in NaNs, leading to broken rendering.
	uv1_triplanar_sharpness = CLAMP(p_sharpness, 0.0, 150.0);
	_material_set_param(shader_names->uv1_blend_sharpness, uv1_triplanar_sharpness);
}

float BaseMaterial3D::get_uv1_triplanar_blend_sharpness() const {
	return uv1_triplanar_sharpness;
}

void BaseMaterial3D::set_uv2_scale(const Vector3 &p_scale) {
	uv2_scale = p_scale;
	_material_set_param(shader_names->uv2_scale, p_scale);
}

Vector3 BaseMaterial3D::get_uv2_scale() const {
	return uv2_scale;
}

void BaseMaterial3D::set_uv2_offset(const Vector3 &p_offset) {
	uv2_offset = p_offset;
	_material_set_param(shader_names->uv2_offset, p_offset);
}

Vector3 BaseMaterial3D::get_uv2_offset() const {
	return uv2_offset;
}

void BaseMaterial3D::set_uv2_triplanar_blend_sharpness(float p_sharpness) {
	// Negative values or values higher than 150 can result in NaNs, leading to broken rendering.
	uv2_triplanar_sharpness = CLAMP(p_sharpness, 0.0, 150.0);
	_material_set_param(shader_names->uv2_blend_sharpness, uv2_triplanar_sharpness);
}

float BaseMaterial3D::get_uv2_triplanar_blend_sharpness() const {
	return uv2_triplanar_sharpness;
}

void BaseMaterial3D::set_billboard_mode(BillboardMode p_mode) {
	billboard_mode = p_mode;
	_queue_shader_change();
	notify_property_list_changed();
}

BaseMaterial3D::BillboardMode BaseMaterial3D::get_billboard_mode() const {
	return billboard_mode;
}

void BaseMaterial3D::set_particles_anim_h_frames(int p_frames) {
	particles_anim_h_frames = p_frames;
	_material_set_param(shader_names->particles_anim_h_frames, p_frames);
}

int BaseMaterial3D::get_particles_anim_h_frames() const {
	return particles_anim_h_frames;
}

void BaseMaterial3D::set_particles_anim_v_frames(int p_frames) {
	particles_anim_v_frames = p_frames;
	_material_set_param(shader_names->particles_anim_v_frames, p_frames);
}

int BaseMaterial3D::get_particles_anim_v_frames() const {
	return particles_anim_v_frames;
}

void BaseMaterial3D::set_particles_anim_loop(bool p_loop) {
	particles_anim_loop = p_loop;
	_material_set_param(shader_names->particles_anim_loop, particles_anim_loop);
}

bool BaseMaterial3D::get_particles_anim_loop() const {
	return particles_anim_loop;
}

void BaseMaterial3D::set_heightmap_deep_parallax(bool p_enable) {
	deep_parallax = p_enable;
	_queue_shader_change();
	notify_property_list_changed();
}

bool BaseMaterial3D::is_heightmap_deep_parallax_enabled() const {
	return deep_parallax;
}

void BaseMaterial3D::set_heightmap_deep_parallax_min_layers(int p_layer) {
	deep_parallax_min_layers = p_layer;
	_material_set_param(shader_names->heightmap_min_layers, p_layer);
}

int BaseMaterial3D::get_heightmap_deep_parallax_min_layers() const {
	return deep_parallax_min_layers;
}

void BaseMaterial3D::set_heightmap_deep_parallax_max_layers(int p_layer) {
	deep_parallax_max_layers = p_layer;
	_material_set_param(shader_names->heightmap_max_layers, p_layer);
}

int BaseMaterial3D::get_heightmap_deep_parallax_max_layers() const {
	return deep_parallax_max_layers;
}

void BaseMaterial3D::set_heightmap_deep_parallax_flip_tangent(bool p_flip) {
	heightmap_parallax_flip_tangent = p_flip;
	_material_set_param(shader_names->heightmap_flip, Vector2(heightmap_parallax_flip_tangent ? -1 : 1, heightmap_parallax_flip_binormal ? -1 : 1));
}

bool BaseMaterial3D::get_heightmap_deep_parallax_flip_tangent() const {
	return heightmap_parallax_flip_tangent;
}

void BaseMaterial3D::set_heightmap_deep_parallax_flip_binormal(bool p_flip) {
	heightmap_parallax_flip_binormal = p_flip;
	_material_set_param(shader_names->heightmap_flip, Vector2(heightmap_parallax_flip_tangent ? -1 : 1, heightmap_parallax_flip_binormal ? -1 : 1));
}

bool BaseMaterial3D::get_heightmap_deep_parallax_flip_binormal() const {
	return heightmap_parallax_flip_binormal;
}

void BaseMaterial3D::set_grow_enabled(bool p_enable) {
	grow_enabled = p_enable;
	_queue_shader_change();
	notify_property_list_changed();
}

bool BaseMaterial3D::is_grow_enabled() const {
	return grow_enabled;
}

void BaseMaterial3D::set_alpha_scissor_threshold(float p_threshold) {
	alpha_scissor_threshold = p_threshold;
	_material_set_param(shader_names->alpha_scissor_threshold, p_threshold);
}

float BaseMaterial3D::get_alpha_scissor_threshold() const {
	return alpha_scissor_threshold;
}

void BaseMaterial3D::set_alpha_hash_scale(float p_scale) {
	alpha_hash_scale = p_scale;
	_material_set_param(shader_names->alpha_hash_scale, p_scale);
}

float BaseMaterial3D::get_alpha_hash_scale() const {
	return alpha_hash_scale;
}

void BaseMaterial3D::set_alpha_antialiasing_edge(float p_edge) {
	alpha_antialiasing_edge = p_edge;
	_material_set_param(shader_names->alpha_antialiasing_edge, p_edge);
}

float BaseMaterial3D::get_alpha_antialiasing_edge() const {
	return alpha_antialiasing_edge;
}

void BaseMaterial3D::set_grow(float p_grow) {
	grow = p_grow;
	_material_set_param(shader_names->grow, p_grow);
}

float BaseMaterial3D::get_grow() const {
	return grow;
}

static Vector4 _get_texture_mask(BaseMaterial3D::TextureChannel p_channel) {
	static const Vector4 masks[5] = {
		Vector4(1, 0, 0, 0),
		Vector4(0, 1, 0, 0),
		Vector4(0, 0, 1, 0),
		Vector4(0, 0, 0, 1),
		Vector4(0.3333333, 0.3333333, 0.3333333, 0),
	};

	return masks[p_channel];
}

void BaseMaterial3D::set_metallic_texture_channel(TextureChannel p_channel) {
	ERR_FAIL_INDEX(p_channel, 5);
	metallic_texture_channel = p_channel;
	_material_set_param(shader_names->metallic_texture_channel, _get_texture_mask(p_channel));
}

BaseMaterial3D::TextureChannel BaseMaterial3D::get_metallic_texture_channel() const {
	return metallic_texture_channel;
}

void BaseMaterial3D::set_roughness_texture_channel(TextureChannel p_channel) {
	ERR_FAIL_INDEX(p_channel, 5);
	roughness_texture_channel = p_channel;
	_queue_shader_change();
}

BaseMaterial3D::TextureChannel BaseMaterial3D::get_roughness_texture_channel() const {
	return roughness_texture_channel;
}

void BaseMaterial3D::set_ao_texture_channel(TextureChannel p_channel) {
	ERR_FAIL_INDEX(p_channel, 5);
	ao_texture_channel = p_channel;
	_material_set_param(shader_names->ao_texture_channel, _get_texture_mask(p_channel));
}

BaseMaterial3D::TextureChannel BaseMaterial3D::get_ao_texture_channel() const {
	return ao_texture_channel;
}

void BaseMaterial3D::set_hair_mask_texture_channel(TextureChannel p_channel) {
	ERR_FAIL_INDEX(int(p_channel), 5);
	hair_mask_texture_channel = p_channel;
	_material_set_param(shader_names->hair_mask_texture_channel, _get_texture_mask(p_channel));
}

BaseMaterial3D::TextureChannel BaseMaterial3D::get_hair_mask_texture_channel() const {
	return hair_mask_texture_channel;
}

void BaseMaterial3D::set_wetness_porosity(float p_porosity) {
	wetness_porosity = CLAMP(p_porosity, 0.0f, 1.0f);
	_material_set_param(shader_names->wetness_porosity, wetness_porosity);
}

float BaseMaterial3D::get_wetness_porosity() const {
	return wetness_porosity;
}

void BaseMaterial3D::set_wetness_amount(float p_amount) {
	wetness_amount = CLAMP(p_amount, 0.0f, 1.0f);
	_material_set_param(shader_names->wetness_amount, wetness_amount);
}

float BaseMaterial3D::get_wetness_amount() const {
	return wetness_amount;
}

void BaseMaterial3D::set_wetness_from_weather(bool p_enable) {
	if (wetness_from_weather == p_enable) {
		return;
	}
	wetness_from_weather = p_enable;
	_queue_shader_change();
}

bool BaseMaterial3D::is_wetness_from_weather() const {
	return wetness_from_weather;
}

void BaseMaterial3D::set_wetness_canopy(bool p_enable) {
	if (wetness_canopy == p_enable) {
		return;
	}
	wetness_canopy = p_enable;
	_queue_shader_change();
}

bool BaseMaterial3D::is_wetness_canopy() const {
	return wetness_canopy;
}

void BaseMaterial3D::set_water_light(bool p_enable) {
	if (water_light == p_enable) {
		return;
	}
	water_light = p_enable;
	_queue_shader_change();
}

bool BaseMaterial3D::is_water_light() const {
	return water_light;
}

void BaseMaterial3D::set_camera_cutout(bool p_enable) {
	if (camera_cutout == p_enable) {
		return;
	}
	camera_cutout = p_enable;
	_queue_shader_change();
}

bool BaseMaterial3D::is_camera_cutout() const {
	return camera_cutout;
}

void BaseMaterial3D::set_wetness_standing_water(bool p_enable) {
	if (wetness_standing_water == p_enable) {
		return;
	}
	wetness_standing_water = p_enable;
	_queue_shader_change();
}

bool BaseMaterial3D::is_wetness_standing_water() const {
	return wetness_standing_water;
}

void BaseMaterial3D::set_wetness_standing_relief(float p_mm) {
	wetness_standing_relief = CLAMP(p_mm, 0.0f, 50.0f);
	_material_set_param(shader_names->wetness_standing_relief, wetness_standing_relief);
}

float BaseMaterial3D::get_wetness_standing_relief() const {
	return wetness_standing_relief;
}

void BaseMaterial3D::set_wetness_moving(bool p_enable) {
	if (wetness_moving == p_enable) {
		return;
	}
	wetness_moving = p_enable;
	_queue_shader_change();
}

bool BaseMaterial3D::is_wetness_moving() const {
	return wetness_moving;
}

void BaseMaterial3D::set_wetness_body(bool p_enable) {
	if (wetness_body == p_enable) {
		return;
	}
	wetness_body = p_enable;
	_queue_shader_change();
}

bool BaseMaterial3D::is_wetness_body() const {
	return wetness_body;
}

void BaseMaterial3D::set_glaze(bool p_enable) {
	if (glaze == p_enable) {
		return;
	}
	glaze = p_enable;
	_queue_shader_change();
}

bool BaseMaterial3D::is_glaze() const {
	return glaze;
}

void BaseMaterial3D::set_snow_amount(float p_amount) {
	snow_amount = CLAMP(p_amount, 0.0f, 1.0f);
	_material_set_param(shader_names->snow_amount, snow_amount);
}

float BaseMaterial3D::get_snow_amount() const {
	return snow_amount;
}

void BaseMaterial3D::set_snow_max_slope(float p_degrees) {
	snow_max_slope = CLAMP(p_degrees, 0.0f, 90.0f);
	_material_set_param(shader_names->snow_max_slope, snow_max_slope);
}

float BaseMaterial3D::get_snow_max_slope() const {
	return snow_max_slope;
}

void BaseMaterial3D::set_snow_from_weather(bool p_enable) {
	if (snow_from_weather == p_enable) {
		return;
	}
	snow_from_weather = p_enable;
	_queue_shader_change();
}

bool BaseMaterial3D::is_snow_from_weather() const {
	return snow_from_weather;
}

void BaseMaterial3D::set_snow_on_body(bool p_enable) {
	if (snow_on_body == p_enable) {
		return;
	}
	snow_on_body = p_enable;
	_queue_shader_change();
}

bool BaseMaterial3D::is_snow_on_body() const {
	return snow_on_body;
}

void BaseMaterial3D::set_ground_deform_patch(bool p_enable) {
	if (ground_deform_patch == p_enable) {
		return;
	}
	ground_deform_patch = p_enable;
	_queue_shader_change();
}

bool BaseMaterial3D::is_ground_deform_patch() const {
	return ground_deform_patch;
}

void BaseMaterial3D::set_ground_mud_clod(bool p_enable) {
	if (ground_mud_clod == p_enable) {
		return;
	}
	ground_mud_clod = p_enable;
	_queue_shader_change();
}

bool BaseMaterial3D::is_ground_mud_clod() const {
	return ground_mud_clod;
}

String BaseMaterial3D::_ground_deform_code(bool p_patch_uniform, bool p_patch) {
	String code = R"(
// Ground deformation (docs/ideas/ground-deform.md): GroundSurface3D's field of dents and rims over its
// ground lattice. On the patch (GroundSurface3D's copy of this material) a vertex moves to the deformed
// surface; on the terrain it is lowered under the patch, so prints below the ground show in both renderers.
global uniform sampler2D ground_deform_map; // dent, rim (m), albedo and roughness factors
global uniform vec4 ground_deform_rect; // x, z, size, texel (m); size 0 = none
global uniform sampler2D ground_deform_height; // the ground, m
global uniform vec4 ground_deform_height_rect;
global uniform vec4 ground_deform_skirt; // depth, margin, fade (m)
global uniform sampler2D ground_deform_near_map; // the finer near field, as ground_deform_map
global uniform vec4 ground_deform_near_rect; // x, z, size, texel (m); size 0 = none
global uniform sampler2D ground_ripple_map; // wind ripples: height (m), share of sand they show on
global uniform vec4 ground_ripple_rect; // x, z, size, cell (m); size 0 = none
global uniform sampler2D ground_ripple_far : filter_linear_mipmap_anisotropic, repeat_enable; // the grown field's slope
global uniform sampler2D ground_wet_map : filter_linear, repeat_disable; // pore water: wetness, sheen; last row its rect
global uniform sampler2D ground_mud_albedo : source_color, filter_linear_mipmap_anisotropic, repeat_enable; // the mud scan
global uniform sampler2D ground_mud_normal : hint_normal, filter_linear_mipmap_anisotropic, repeat_enable;
global uniform sampler2D ground_mud_roughness : hint_default_white, filter_linear_mipmap_anisotropic, repeat_enable;
global uniform sampler2D ground_mud_height : hint_default_white, filter_linear_mipmap_anisotropic, repeat_enable;
global uniform vec4 ground_mud_params; // 1 / tile, normal strength, 0, on
global uniform sampler2D ground_sand_scan_albedo : source_color, filter_linear_mipmap_anisotropic, repeat_enable; // the sand scans
global uniform sampler2D ground_sand_scan_normal : hint_normal, filter_linear_mipmap_anisotropic, repeat_enable;
global uniform sampler2D ground_sand_scan_roughness : hint_default_white, filter_linear_mipmap_anisotropic, repeat_enable;
global uniform sampler2D ground_sand_scan_height : hint_default_white, filter_linear_mipmap_anisotropic, repeat_enable;
global uniform vec4 ground_sand_scan_params; // 1 / tile, normal strength, roughness mean, on
global uniform sampler2D ground_beach_scan_albedo : source_color, filter_linear_mipmap_anisotropic, repeat_enable;
global uniform sampler2D ground_beach_scan_normal : hint_normal, filter_linear_mipmap_anisotropic, repeat_enable;
global uniform sampler2D ground_beach_scan_roughness : hint_default_white, filter_linear_mipmap_anisotropic, repeat_enable;
global uniform sampler2D ground_beach_scan_height : hint_default_white, filter_linear_mipmap_anisotropic, repeat_enable;
global uniform vec4 ground_beach_scan_params;
global uniform vec4 ground_beach_band; // sea level, beach height (m), 0, on
)";
	if (p_patch_uniform) {
		code += "uniform bool ground_deform_patch = false;\n";
	} else {
		code += vformat("const bool ground_deform_patch = %s;\n", p_patch ? "true" : "false");
	}
	if (p_patch_uniform || p_patch) {
		// Bumped by GroundSurface3D each frame its field's texture is rewritten: the path tracer recaptures vertex()
		// output when a material parameter changes, not when a texture it samples is rewritten in place.
		code += "uniform float ground_deform_serial = 0.0;\n";
	}
	code += R"(
// The near field's weight at p_xz: 1 inside its square, faded to 0 over its outer metre
// (GroundSurface3D::NEAR_BLEND). A metre, not less: a rut or print row coming in from outside starts fresh
// at the near field's edge (its first stamps shove up a heap the main field made long before), and that
// start must lie where the main field still shows.
float ground_deform_near_weight(vec2 p_xz) {
	if (ground_deform_near_rect.z <= 0.0) {
		return 0.0;
	}
	vec2 e = min(p_xz - ground_deform_near_rect.xy, ground_deform_near_rect.xy + ground_deform_near_rect.z - p_xz);
	return smoothstep(0.0, 1.0, min(e.x, e.y));
}
vec4 ground_deform_sample(vec2 p_xz) {
	vec2 uv = (p_xz - ground_deform_rect.xy) / ground_deform_rect.z;
	if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) {
		return vec4(0.0, 0.0, 1.0, 1.0);
	}
	vec4 d = textureLod(ground_deform_map, uv, 0.0);
	float nw = ground_deform_near_weight(p_xz);
	if (nw > 0.0) {
		d = mix(d, textureLod(ground_deform_near_map, (p_xz - ground_deform_near_rect.xy) / ground_deform_near_rect.z, 0.0), nw);
	}
	return d;
}
// Where a wet track's water lies on printed ground (WeatherMap3D contact wetness, whose texels are 12.5 cm): in the
// prints and tread lines the field pressed, 0 between them, so the wet follows a sole's or a tyre's outline and the
// contact map sets only how wet it is. 1 off the field, eased in over its outer metre.
float ground_contact_shape(vec2 p_xz) {
	if (ground_deform_rect.z <= 0.0) {
		return 1.0;
	}
	vec2 e = min(p_xz - ground_deform_rect.xy, ground_deform_rect.xy + ground_deform_rect.z - p_xz);
	float in_field = smoothstep(0.5, 1.5, min(e.x, e.y));
	if (in_field <= 0.0) {
		return 1.0;
	}
	return mix(1.0, smoothstep(0.0005, 0.002, ground_deform_sample(p_xz).r), in_field);
}
// The deformation's own relief at p_xz (m, up): what is laid less what is pressed, with standing water's level.
float ground_deform_relief(vec2 p_xz) {
	vec4 d = ground_deform_sample(p_xz);
	return max(d.g, 0.0) - d.r;
}
// The deformed ground (R: the net depression, dent less rim) and, on top, its standing water (G, mud stage 2).
float ground_deform_surface(vec2 p_xz) {
	vec4 d = ground_deform_sample(p_xz);
	return textureLod(ground_deform_height, (p_xz - ground_deform_height_rect.xy) / ground_deform_height_rect.zw, 0.0).r - d.r;
}
// Wind ripples on the patch's middle (GroundSurface3D wind_ripples): m, faded out over the layer's last 0.4 m.
float ground_ripple(vec2 p_xz) {
	if (ground_ripple_rect.z <= 0.0) {
		return 0.0;
	}
	vec2 uv = (p_xz - ground_ripple_rect.xy) / ground_ripple_rect.z;
	vec2 e = min(uv, 1.0 - uv) * ground_ripple_rect.z;
	if (min(e.x, e.y) <= 0.0) {
		return 0.0;
	}
	// The window is the map's first n rows (under it: the sand share over the patch and a row of numbers).
	float rows = float(textureSize(ground_ripple_map, 0).y);
	uv.y *= (ground_ripple_rect.z / max(ground_ripple_rect.w, 1e-4)) / rows;
	vec2 r = textureLod(ground_ripple_map, uv, 0.0).rg;
	// Faded in over the outer 15% of the window, so its edge does not show as a line.
	return r.x * r.y * smoothstep(ground_ripple_rect.w, 0.15 * ground_ripple_rect.z, min(e.x, e.y));
}
// Far ripples: past the window, the grown field (periodic) as a slope on the rest of the patch where there is
// sand, faded in as the window's own ripples fade out. Returns the slope (dh/dx, dh/dz) times its weight; the
// path tracer reads the same map (scene_raytracing_raygen.glsl).
// The ripples' variation (nothing repeating may show): the grown field tiles every few metres, so each point reads
// it through a three-octave world-space warp (crests turn and change spacing over tens of metres and bend over a
// few) and edge dislocations in pairs along the crests (a crest forks into two and rejoins: the Y-junctions of
// real ripple fields), with a height that wanders between 20 and 100% and smooth sheets between fields. p_k is the grown field's dominant wave
// vector (rad/m), so a dislocation shifts its crests by exactly one wavelength. The real ripples' window is filled
// through the same lines (GroundRipples::vary), so the two meet crest to crest.
float ground_ripple_hash(ivec2 p_c, uint p_s) {
	uint h = (uint(p_c.x) * 0x8da6b343u) ^ (uint(p_c.y) * 0xd8163841u) ^ (p_s * 0xcb1ab31fu);
	h = (h ^ (h >> 16u)) * 0x7feb352du;
	h = (h ^ (h >> 15u)) * 0x846ca68bu;
	h ^= h >> 16u;
	return float(h >> 8u) * (1.0 / 16777216.0);
}
float ground_ripple_vn(vec2 p_p, uint p_s) {
	vec2 i = floor(p_p);
	vec2 f = p_p - i;
	vec2 u = f * f * (3.0 - 2.0 * f);
	ivec2 c = ivec2(i);
	return mix(mix(ground_ripple_hash(c, p_s), ground_ripple_hash(c + ivec2(1, 0), p_s), u.x), mix(ground_ripple_hash(c + ivec2(0, 1), p_s), ground_ripple_hash(c + ivec2(1, 1), p_s), u.x), u.y);
}
// The ripple field's patchy height (the amplitude ground_ripple_vary() returns), alone.
float ground_ripple_amp(vec2 p) {
	float amp = mix(0.2, 1.0, smoothstep(0.1, 0.9, 0.5 * ground_ripple_vn(p / 6.0, 7u) + 0.5 * ground_ripple_vn(p / 1.8, 8u)));
	amp *= smoothstep(0.36, 0.6, 0.7 * ground_ripple_vn(p / 16.0, 15u) + 0.3 * ground_ripple_vn(p / 5.0, 16u));
	return amp;
}
vec3 ground_ripple_vary(vec2 p_xz, vec2 p_k) {
	vec2 p = p_xz;
	vec2 o = 4.0 * (vec2(ground_ripple_vn(p / 24.0, 1u), ground_ripple_vn(p / 24.0, 2u)) - 0.5);
	o += 1.2 * (vec2(ground_ripple_vn(p / 6.0, 3u), ground_ripple_vn(p / 6.0, 4u)) - 0.5);
	o += 0.06 * (vec2(ground_ripple_vn(p / 1.7, 5u), ground_ripple_vn(p / 1.7, 6u)) - 0.5);
	// Ripple fields on a real beach are patchy over tens of metres: smooth sheets where the surface was damp or
	// crusted when the wind blew (beach moisture patchiness, Davidson-Arnott et al. 2008; Bauer et al. 2009)
	// between fields of low and full ripples, so no even texture runs to the horizon.
	float amp = ground_ripple_amp(p);
	float kk = dot(p_k, p_k);
	if (kk > 0.0) {
		vec2 kn = p_k / sqrt(kk);
		vec2 t = vec2(-kn.y, kn.x);
		// Spacing: a stretch along the crests' normal only, so crests crowd and open by up to a fifth over a few metres.
		o += kn * (0.3 * (ground_ripple_vn(vec2(dot(p, kn) / 2.5, dot(p, t) / 6.0), 14u) - 0.5));
		ivec2 c0 = ivec2(floor(p / 2.0));
		float ph = 0.0;
		for (int dz = -1; dz <= 1; dz++) {
			for (int dx = -1; dx <= 1; dx++) {
				ivec2 c = c0 + ivec2(dx, dz);
				if (ground_ripple_hash(c, 9u) >= 0.5) {
					continue;
				}
				vec2 m = (vec2(c) + vec2(ground_ripple_hash(c, 10u), ground_ripple_hash(c, 11u))) * 2.0;
				float hl = 0.15 + 0.3 * ground_ripple_hash(c, 12u);
				vec2 da = p - (m - t * hl);
				vec2 db = p - (m + t * hl);
				float sgn = ground_ripple_hash(c, 13u) < 0.5 ? -1.0 : 1.0;
				ph += sgn * atan(da.x * db.y - da.y * db.x, dot(da, db)) * (1.0 - smoothstep(0.9, 1.9, length(p - m)));
			}
		}
		o += p_k * (ph / kk);
	}
	return vec3(o, amp);
}
// p_fp: the pixel's width on the ground (m), its narrow axis. Crests closer than about three pixels fade out: drawn
// any finer they alias into even moire bands (a stripe pattern no real field has, worst through the water's
// refraction, which resamples the screen), so the far ripples are prefiltered to the pixel as LEAN-style filtering
// would. Returns the slope (x, z) and an albedo factor (the unresolved crests' tone), and in p_sort the grain
// sorting's tint on the window's ripples and the far ones. Past the patch it carries on over the dune field (far_ripples).
// Grain sorting on wind ripples (GroundSurface3D ripple_sorting): the wind rolls the coarse grains up to the crests
// and leaves the small dense ones (magnetite, ilmenite, garnet) in the troughs, so a ripple field shows dark lines
// in its troughs and paler, coarser crests (Bagnold 1941; Anderson and Bunas 1993; Sharp 1963). p_t: the ripple's
// height in standard deviations of the grown field's (troughs below 0); the dark lag patchy over metres, as the
// heavy-mineral share is. p_resolved: 1 where the crests are resolved; finer, the pixel takes the bands' mean,
// scaled by p_amp, the field's height there (LEAN's point again: an unresolved pattern is its statistics).
vec3 ground_ripple_sort_tint(float p_t, vec2 p_xz, float p_resolved, float p_amp) {
	float heavy = mix(0.35, 1.0, ground_ripple_vn(p_xz / 7.0, 31u));
	vec3 lag = mix(vec3(1.0), vec3(0.5, 0.48, 0.47), 0.6 * heavy);
	vec3 coarse = vec3(1.05, 1.0, 0.92);
	vec3 rt = mix(vec3(1.0), lag, smoothstep(0.2, 0.75, -p_t)) * mix(vec3(1.0), coarse, smoothstep(0.3, 0.8, p_t));
	// About a fifth of a ripple's length lies in each band.
	vec3 mt = mix(vec3(1.0), mix(vec3(1.0), lag, 0.25) * mix(vec3(1.0), coarse, 0.25), clamp(p_amp, 0.0, 1.0));
	return mix(mt, rt, p_resolved);
}
// The coarse lag's share on an interdune flat (the dune tone's lag term): the floors between dunes, flat, patchy.
float ground_dune_lag(vec2 p_xz, float p_normal_y, float p_interdune) {
	if (p_interdune < 0.0) {
		return 0.0;
	}
	float thin = p_interdune;
	return thin * smoothstep(0.93, 0.98, p_normal_y) * mix(0.45, 1.0, ground_ripple_vn(p_xz / 23.0, 43u));
}
// Granule ripples (megaripples) on that lag: the coarse grains the wind cannot lift creep up into long, low ripples
// 0.5 to 2 m apart and up to 5 cm high (ripple index about 25), broad crests armoured with coarse granules over
// troughs of finer sand (Sharp 1963; Ellwood, Evans and Wilson 1975; Yizhaq 2008; Lammel et al. 2018). In plan the
// crests are sinuous and fork in Y-junctions, and each fades out along its length over a few metres. Crests run
// across p_wind, the dune-building wind (unit, x and z). p_weight: the lag's share; p_fp: the pixel's footprint (m),
// crests closer than about four pixels fade to their mean tone. Returns the slope (dh/dx, dh/dz); p_tint: the albedo
// factor (the crests' coarse grains, paler than the troughs' fines).
// The phase (in wavelengths): the spacing wanders between about 0.5 and 2 m (a warp along the wind whose slope adds
// to or takes from the 1.1 m mean) and the crests bend over metres; they end by tapering out (no phase defects:
// a defect's closed contours read as small rimmed pits).
float ground_granule_phase(vec2 p_xz, vec2 p_k, vec2 p_t) {
	float along = dot(p_xz, p_k);
	float across = dot(p_xz, p_t);
	float s = along / 1.1 + 2.5 * ground_ripple_vn(vec2(along / 6.0, across / 5.0), 52u) + 1.2 * ground_ripple_vn(p_xz / 9.0, 51u);
	return s;
}
vec2 ground_granule_ripples(vec2 p_xz, float p_weight, vec2 p_wind, float p_fp, out vec3 p_tint) {
	p_tint = vec3(1.0);
	if (p_weight <= 0.0 || dot(p_wind, p_wind) < 0.5) {
		return vec2(0.0);
	}
	vec2 k = p_wind;
	vec2 t = vec2(-k.y, k.x);
	float along = dot(p_xz, k);
	float across = dot(p_xz, t);
	// Crests tens of wavelengths long that taper out at their ends (or merge at a fork).
	float amp = p_weight * smoothstep(0.15, 0.5, ground_ripple_vn(vec2(along / 3.0, across / 15.0), 53u));
	if (amp <= 0.0) {
		return vec2(0.0);
	}
	// The slope from the phase's own gradient (the warp turns the crests), by differences.
	float e = 0.03;
	float s = ground_granule_phase(p_xz, k, t);
	vec2 gs = vec2(ground_granule_phase(p_xz + vec2(e, 0.0), k, t) - s, ground_granule_phase(p_xz + vec2(0.0, e), k, t) - s);
	gs /= e;
	float c = 0.5 + 0.5 * cos(6.2831853 * s);
	// Resolved by the local spacing (1 / |grad s|).
	float lam = 1.0 / max(length(gs), 0.3);
	float resolved = 1.0 - smoothstep(0.15 * lam, 0.3 * lam, p_fp);
	vec3 crest = vec3(1.08, 1.05, 0.99);
	vec3 trough = vec3(0.95, 0.92, 0.87);
	// About a third of a ripple's length is crest: the unresolved pixel takes the mean.
	vec3 rt = mix(trough, crest, smoothstep(0.35, 0.8, c));
	vec3 mt = mix(trough, crest, 0.4);
	p_tint = mix(vec3(1.0), mix(mt, rt, resolved), amp);
	// Low and rounded (h = 0.04 amp c, slopes under 7 degrees, so a low sun leaves no hard-edged dark troughs):
	// dh/dp = 0.04 amp dc/ds grad s.
	float dhds = 0.04 * amp * (-3.14159265 * sin(6.2831853 * s));
	return resolved * dhds * gs;
}
// Dune-scale sand colour (docs/ideas/sand.md, "Dune-scale tone"): three of the changes a dune field shows from afar.
// Rubefaction: iron-oxide coats redden grains that have lain still for millennia (Walker 1979; Pye and Tsoar 2009),
// patchy over hundreds of metres and strongest on the stable sand of the interdunes. Interdune flats: the
// wind strips the fine sand and leaves a coarser, darker lag (Sharp 1963; Lancaster 1995). Slip faces: grain flows of
// fine, well-sorted sand, paler than the windward slope (Bagnold 1941). p_interdune: the interdune floor's share
// (TerrainGenerator3D.get_sand_interdune_at()), below 0 off the dune fields or unknown (only the slip faces show there).
vec3 ground_dune_tone(vec2 p_xz, float p_normal_y, float p_interdune) {
	vec3 t = vec3(1.0);
	if (p_interdune >= 0.0) {
		float thin = p_interdune;
		float age = smoothstep(0.25, 0.7, 0.65 * ground_ripple_vn(p_xz / 420.0, 41u) + 0.35 * ground_ripple_vn(p_xz / 130.0, 42u));
		t *= mix(vec3(1.0), vec3(1.15, 0.93, 0.78), age * (0.7 + 0.3 * thin));
		float lag = ground_dune_lag(p_xz, p_normal_y, p_interdune);
		t *= mix(vec3(1.0), vec3(0.84, 0.74, 0.62), lag);
	}
	// Slopes of about 29 to 33 degrees: the slip face at the sand's repose.
	float slip = smoothstep(0.78, 0.84, p_normal_y) * (1.0 - smoothstep(0.88, 0.93, p_normal_y));
	t *= mix(vec3(1.0), vec3(1.08, 1.07, 1.05), slip);
	return t;
}
// The dune tone's inputs (GroundSurface3D dune_tone), from the ripple map: under the patch, the interdune floors' share
// from its generator (TerrainGenerator3D.get_sand_interdune_at(), below 0 off the dune fields or with none) and the
// ground's sand share (the sand block, G and B); past it, the same share over a kilometre round the patch (the depth rows,
// R, faded out over their outer 15%) and the ground's own share (all sand for a sand ground). Returns (depth, share,
// the depth's weight); (-1, 0, 0) with the tone off (the meta row's fifth texel: x on, yzw the depth rows' rect).
// The ripple map's sixth meta texel: the generator's dune-building wind (xy) and whether granule ripples are on (z).
// Rain pits (GroundSurface3D rain_pits; docs/ideas/sand.md, "Rain pits and rain crust"): each drop digs a crater
// about 2.5 times its own size, some 0.12 of its width deep, ringed by a low rim of the sand it throws out
// (Katsuragi 2010; Zhao, van der Meer and Lohse 2015), 3 to 7 mm across here, with two chances in each 1 cm cell,
// filled by p_cover (the share the rain so far has pitted); p_seed changes the pattern each rain. p_fp: the pixel's
// footprint (m); craters finer than about three pixels fade to their mean, a slightly darker, rougher skin.
// Returns the slope (dh/dx, dh/dz); p_tone: the albedo factor.
vec2 ground_rain_pits(vec2 p_xz, float p_cover, float p_seed, float p_fp, out float p_tone) {
	float res = 1.0 - smoothstep(0.0007, 0.002, p_fp);
	p_tone = 1.0 - 0.05 * p_cover * (1.0 - res);
	if (p_cover <= 0.0 || res <= 0.0) {
		return vec2(0.0);
	}
	ivec2 off = ivec2(int(p_seed) * 7919, int(p_seed) * 104729);
	ivec2 c0 = ivec2(floor(p_xz / 0.01));
	vec2 g = vec2(0.0);
	for (int dz = -1; dz <= 1; dz++) {
		for (int dx = -1; dx <= 1; dx++) {
			ivec2 c = c0 + ivec2(dx, dz);
			for (int k = 0; k < 2; k++) {
				ivec2 ck = c + off + ivec2(k * 50331, 0);
				if (ground_ripple_hash(ck, 61u) >= 0.8 * p_cover) {
					continue;
				}
				vec2 m = (vec2(c) + vec2(ground_ripple_hash(ck, 62u), ground_ripple_hash(ck, 63u))) * 0.01;
				float R = 0.0015 + 0.002 * ground_ripple_hash(ck, 64u) * ground_ripple_hash(ck, 65u);
				vec2 d = p_xz - m;
				float r = length(d);
				float u = r / R;
				if (u >= 1.6 || r < 1e-6) {
					continue;
				}
				// h = -0.24 R (1 - u^2) inside, and a rim 0.072 R high round u = 1.1.
				float rim = (u - 1.1) / 0.25;
				float dhdu = (u < 1.0 ? 0.48 * R * u : 0.0) - 0.072 * R * 8.0 * rim * exp(-rim * rim);
				g += dhdu / R * (d / r);
			}
		}
	}
	return g * res;
}
// The rain's marks on the sand (GroundSurface3D rain_pits): x the share the last rain pitted, y the dried crust's
// share, z the drops' pattern.
vec4 ground_sand_meta6() {
	ivec2 ts = textureSize(ground_ripple_map, 0);
	return ground_ripple_rect.z > 0.0 && ts.x >= 7 ? texelFetch(ground_ripple_map, ivec2(6, ts.y - 1), 0) : vec4(0.0);
}
// Adhesion warts (GroundSurface3D adhesion_warts; docs/ideas/sand.md, "Adhesion warts"): dry grains the wind drives
// onto damp sand stick where they land and build irregular lumps, longer across the wind, about 1 to 2 cm across and
// a few millimetres high, their tops of dry, paler grains (Hunter 1973; Kocurek and Fielder 1982). p_grow: how far
// they have grown (0..1) times the damp share; p_wind: the wind that built them (unit, x and z); p_fp: the pixel's
// footprint (m), lumps finer than about three pixels fade to their mean. Returns the slope (dh/dx, dh/dz); p_cap: the
// share of dry grains on top (it dries the pixel's pore water).
vec2 ground_adhesion_warts(vec2 p_xz, float p_grow, vec2 p_wind, float p_fp, out float p_cap) {
	p_cap = 0.0;
	if (p_grow <= 0.0 || dot(p_wind, p_wind) < 0.5) {
		return vec2(0.0);
	}
	float res = 1.0 - smoothstep(0.002, 0.006, p_fp);
	if (res <= 0.0) {
		p_cap = 0.5 * p_grow;
		return vec2(0.0);
	}
	// Lumps a centimetre or two across, longer across the wind, that merge into a rough skin as they grow: the
	// tops of two octaves of value noise over a threshold that falls with the growth, warped and turned against
	// each other so no lattice shows.
	vec2 k = p_wind;
	vec2 t = vec2(-k.y, k.x);
	// Patchy over decimetres, as the supply of blown grains and the dampness are.
	float gl = p_grow * mix(0.45, 1.0, ground_ripple_vn(p_xz / 0.7, 79u));
	float th = 0.72 - 0.3 * gl;
	float H = 0.002 + 0.003 * gl;
	float e = 0.0015;
	vec3 h3;
	for (int i = 0; i < 3; i++) {
		vec2 q = p_xz + (i == 1 ? vec2(e, 0.0) : (i == 2 ? vec2(0.0, e) : vec2(0.0)));
		vec2 ab = vec2(dot(q, k), dot(q, t));
		ab += 0.005 * vec2(ground_ripple_vn(ab / 0.011, 77u), ground_ripple_vn(ab / 0.011 + 17.3, 78u));
		vec2 ab2 = mat2(vec2(0.8, 0.6), vec2(-0.6, 0.8)) * ab;
		float n = 0.65 * ground_ripple_vn(ab / vec2(0.008, 0.013), 75u) + 0.35 * ground_ripple_vn(ab2 / vec2(0.0035, 0.005), 76u);
		h3[i] = smoothstep(th, th + 0.22, n);
	}
	// The mean dry-topped share where the lumps are finer than the pixel.
	p_cap = mix(0.5 * p_grow, h3.x, res);
	return res * H * vec2(h3.y - h3.x, h3.z - h3.x) / e;
}
// The adhesion warts' state (GroundSurface3D adhesion_warts): xy the wind that built them, z how far they grew.
vec4 ground_sand_meta7() {
	ivec2 ts = textureSize(ground_ripple_map, 0);
	return ground_ripple_rect.z > 0.0 && ts.x >= 8 ? texelFetch(ground_ripple_map, ivec2(7, ts.y - 1), 0) : vec4(0.0);
}
vec4 ground_sand_meta5() {
	ivec2 ts = textureSize(ground_ripple_map, 0);
	return ground_ripple_rect.z > 0.0 && ts.x >= 6 ? texelFetch(ground_ripple_map, ivec2(5, ts.y - 1), 0) : vec4(0.0);
}
// Dust devil tracks (GroundSurface3D add_scour; docs/ideas/sand.md, "Devil tracks"): the foot lifts the bright fine
// grains off the surface and leaves the coarser, darker sand under them, a band about its width (Reiss et al. 2011;
// Balme and Greeley 2006). The share swept, from the tile rows' G over the sand block's rect (the sixth meta texel's w
// says there is any).
float ground_sand_scour_at(vec2 p_xz) {
	if (ground_sand_meta5().w < 0.5) {
		return 0.0;
	}
	vec4 m1 = texelFetch(ground_ripple_map, ivec2(1, textureSize(ground_ripple_map, 0).y - 1), 0);
	vec4 m2 = texelFetch(ground_ripple_map, ivec2(2, textureSize(ground_ripple_map, 0).y - 1), 0);
	int n = int(m2.y + 0.5);
	int sn = int(m2.z + 0.5);
	vec2 su = (p_xz - m1.xy) / max(m1.z, 1e-4) * float(sn) - 0.5;
	if (sn <= 0 || any(lessThan(su, vec2(-0.5))) || any(greaterThan(su, vec2(float(sn) - 0.5)))) {
		return 0.0;
	}
	ivec2 s0 = clamp(ivec2(floor(su)), ivec2(0), ivec2(sn - 1));
	ivec2 s1 = clamp(s0 + 1, ivec2(0), ivec2(sn - 1));
	vec2 sf = clamp(su - floor(su), 0.0, 1.0);
	int r0 = n + sn;
	return mix(mix(texelFetch(ground_ripple_map, ivec2(s0.x, r0 + s0.y), 0).g, texelFetch(ground_ripple_map, ivec2(s1.x, r0 + s0.y), 0).g, sf.x),
			mix(texelFetch(ground_ripple_map, ivec2(s0.x, r0 + s1.y), 0).g, texelFetch(ground_ripple_map, ivec2(s1.x, r0 + s1.y), 0).g, sf.x), sf.y);
}
// The tracks' tone: a little darker and warmer where the fines went (the interdune lag's hue, much weaker: only the
// surface skin is gone).
vec3 ground_scour_tone(float p_scour) {
	return mix(vec3(1.0), vec3(0.9, 0.87, 0.82), clamp(p_scour, 0.0, 1.0));
}
vec4 ground_sand_at(vec2 p_xz) {
	if (ground_ripple_rect.z <= 0.0) {
		return vec4(-1.0, 0.0, 0.0, 0.0);
	}
	ivec2 ts = textureSize(ground_ripple_map, 0);
	vec4 m4 = ts.x >= 5 ? texelFetch(ground_ripple_map, ivec2(4, ts.y - 1), 0) : vec4(0.0);
	if (m4.x < 0.5) {
		return vec4(-1.0, 0.0, 0.0, 0.0);
	}
	vec4 m1 = texelFetch(ground_ripple_map, ivec2(1, ts.y - 1), 0);
	vec4 m2 = texelFetch(ground_ripple_map, ivec2(2, ts.y - 1), 0);
	vec4 m3 = texelFetch(ground_ripple_map, ivec2(3, ts.y - 1), 0);
	int n = int(m2.y + 0.5);
	int sn = int(m2.z + 0.5);
	vec2 su = (p_xz - m1.xy) / m1.z * float(sn) - 0.5;
	if (sn > 0 && all(greaterThanEqual(su, vec2(-0.5))) && all(lessThanEqual(su, vec2(float(sn) - 0.5)))) {
		ivec2 s0 = clamp(ivec2(floor(su)), ivec2(0), ivec2(sn - 1));
		ivec2 s1 = clamp(s0 + 1, ivec2(0), ivec2(sn - 1));
		vec2 sf = clamp(su - floor(su), 0.0, 1.0);
		vec3 a = texelFetch(ground_ripple_map, ivec2(s0.x, n + s0.y), 0).gba;
		vec3 b = texelFetch(ground_ripple_map, ivec2(s1.x, n + s0.y), 0).gba;
		vec3 c = texelFetch(ground_ripple_map, ivec2(s0.x, n + s1.y), 0).gba;
		vec3 d = texelFetch(ground_ripple_map, ivec2(s1.x, n + s1.y), 0).gba;
		vec3 r = mix(mix(a, b, sf.x), mix(c, d, sf.x), sf.y);
		// A corner off the dune fields: none of the depth's tone (no blend to a made-up depth).
		// The blown share eases to the ground's past the block (all of it) over the block's outer 4 m, so nothing the
		// share gates stops at the block's edge.
		vec2 be = min(p_xz - m1.xy, m1.xy + m1.z - p_xz);
		r.z = mix(1.0, r.z, smoothstep(0.0, 4.0, min(be.x, be.y)));
		return min(min(a.x, b.x), min(c.x, d.x)) < 0.0 ? vec4(-1.0, r.y, 0.0, r.z) : vec4(r.xy, 1.0, r.z);
	}
	int dn = ts.y - 1 - (n + sn + n);
	vec2 du = (p_xz - m4.yz) / max(m4.w, 1e-4) * float(dn) - 0.5;
	if (dn <= 0 || any(lessThan(du, vec2(-0.5))) || any(greaterThan(du, vec2(float(dn) - 0.5)))) {
		return vec4(-1.0, m3.z, 0.0, 1.0);
	}
	int r0 = n + sn + n;
	ivec2 d0 = clamp(ivec2(floor(du)), ivec2(0), ivec2(dn - 1));
	ivec2 d1 = clamp(d0 + 1, ivec2(0), ivec2(dn - 1));
	vec2 df = clamp(du - floor(du), 0.0, 1.0);
	vec4 q = vec4(texelFetch(ground_ripple_map, ivec2(d0.x, r0 + d0.y), 0).r, texelFetch(ground_ripple_map, ivec2(d1.x, r0 + d0.y), 0).r,
			texelFetch(ground_ripple_map, ivec2(d0.x, r0 + d1.y), 0).r, texelFetch(ground_ripple_map, ivec2(d1.x, r0 + d1.y), 0).r);
	if (min(min(q.x, q.y), min(q.z, q.w)) < 0.0) {
		return vec4(-1.0, m3.z, 0.0, 1.0);
	}
	vec2 de = min(p_xz - m4.yz, m4.yz + m4.w - p_xz);
	return vec4(mix(mix(q.x, q.y, df.x), mix(q.z, q.w, df.x), df.y), m3.z, smoothstep(0.0, 0.15 * m4.w, min(de.x, de.y)), 1.0);
}
vec3 ground_ripple_far_slope(vec2 p_xz, float p_fp, float p_normal_y, float p_far_share, out vec3 p_sort) {
	p_sort = vec3(1.0);
	if (ground_ripple_rect.z <= 0.0) {
		return vec3(0.0, 0.0, 1.0);
	}
	ivec2 ts = textureSize(ground_ripple_map, 0);
	vec4 m1 = texelFetch(ground_ripple_map, ivec2(1, ts.y - 1), 0);
	vec4 m2 = texelFetch(ground_ripple_map, ivec2(2, ts.y - 1), 0);
	vec4 m3 = texelFetch(ground_ripple_map, ivec2(3, ts.y - 1), 0);
	if (m2.x < 0.5) {
		return vec3(0.0, 0.0, 1.0);
	}
	int n = int(m2.y + 0.5);
	int sn = int(m2.z + 0.5);
	// Past the patch's sand block, the dune field's own (GroundSurface3D far_ripples): the material's sand share
	// (p_far_share; below 0, the ground's: all sand when the GroundSurface3D's ground is sand), eased in over the
	// block's outer 4 m so its square never shows.
	float far = m2.w > 0.5 ? (p_far_share < 0.0 ? m3.z : p_far_share) : 0.0;
	float sand = far;
	vec2 su = (p_xz - m1.xy) / m1.z * float(sn) - 0.5;
	if (all(greaterThanEqual(su, vec2(-0.5))) && all(lessThanEqual(su, vec2(float(sn) - 0.5)))) {
		ivec2 s0 = clamp(ivec2(floor(su)), ivec2(0), ivec2(sn - 1));
		ivec2 s1 = clamp(s0 + 1, ivec2(0), ivec2(sn - 1));
		vec2 sf = clamp(su - floor(su), 0.0, 1.0);
		float block = mix(mix(texelFetch(ground_ripple_map, ivec2(s0.x, n + s0.y), 0).r, texelFetch(ground_ripple_map, ivec2(s1.x, n + s0.y), 0).r, sf.x),
				mix(texelFetch(ground_ripple_map, ivec2(s0.x, n + s1.y), 0).r, texelFetch(ground_ripple_map, ivec2(s1.x, n + s1.y), 0).r, sf.x), sf.y);
		vec2 be = min(p_xz - m1.xy, m1.xy + m1.z - p_xz);
		sand = mix(far, block, m2.w > 0.5 ? smoothstep(0.0, 4.0, min(be.x, be.y)) : 1.0);
	}
	vec2 uv = (p_xz - ground_ripple_rect.xy) / ground_ripple_rect.z;
	vec2 e = min(uv, 1.0 - uv) * ground_ripple_rect.z;
	float live = min(e.x, e.y) > 0.0 ? smoothstep(ground_ripple_rect.w, 0.15 * ground_ripple_rect.z, min(e.x, e.y)) : 0.0;
	// None on a slip face: past about 30 degrees the sand avalanches and the ripples are buried (Bagnold 1941).
	float w = sand * (1.0 - live) * smoothstep(0.85, 0.91, p_normal_y);
	float lam = dot(m3.xy, m3.xy) > 0.0 ? 6.2831853 / length(m3.xy) : 0.11;
	float resolved = 1.0 - smoothstep(0.22 * lam, 0.4 * lam, p_fp);
	// The window's own ripples, in the grown field's units (m3.w, its spread; 0 with the sorting off).
	if (m3.w > 0.0 && live > 0.0) {
		p_sort = ground_ripple_sort_tint(ground_ripple(p_xz) / m3.w, p_xz, resolved, 0.0);
	}
	if (w <= 0.0) {
		return vec3(0.0, 0.0, 1.0);
	}
	// Cell c's centre is at c * cell, its texel (c mod n).
	// Shader level of detail (Olano, Kuehne and Simmons 2003): where the crests are finer than the pixel only the
	// field's patchy height is used (the tone), so the warp and the dislocation loop are skipped there.
	vec3 vr = resolved > 0.0 ? ground_ripple_vary(p_xz, m3.xy) : vec3(0.0, 0.0, ground_ripple_amp(p_xz));
	// Crests finer than the pixel still shade it: each lee slope's share in the low light, the reason a ripple field
	// reads as a patchy tone across a dune from far off (LEAN mapping's point, Olano and Baker 2010: unresolved
	// slopes become the pixel's statistics, not its normal). Up to 15% darker at full height, by the field's
	// patchy amplitude.
	float tone = 1.0 - 0.15 * w * vr.z * (1.0 - resolved);
	vec2 tuv = ((p_xz + vr.xy) / ground_ripple_rect.w + 0.5) / m1.w * ground_ripple_rect.w;
	vec3 tf = resolved > 0.0 ? texture(ground_ripple_far, tuv).rgb : vec3(0.0);
	if (m3.w > 0.0) {
		p_sort *= mix(vec3(1.0), ground_ripple_sort_tint(vr.z * tf.z, p_xz, resolved, vr.z), w);
	}
	w *= resolved;
	if (w <= 0.0) {
		return vec3(0.0, 0.0, tone);
	}
	return vec3(w * vr.z * tf.xy, tone);
}
// The ground's pore water at p_world (sand stage 4): (wetness, standing film) for Lagarde 2013's wet surfaces,
// and the share of loose dry sand that shows its grains (sand glints); the path tracer reads the same map
// (scene_raytracing_raygen.glsl). The fine lattice's block, faded by its weight (A) into the far lattice's block
// (GroundSurface3D::_wet_publish()), so wet ground carries on past the patch with no edge.
vec4 ground_wet_block(vec2 p_xz, vec4 p_rect, int p_block, ivec2 p_ts, float p_rows) {
	vec2 uv = (p_xz - p_rect.xy) / max(p_rect.z, 1e-3);
	if (p_rect.z <= 0.0 || any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) {
		return vec4(0.0);
	}
	float v = clamp(uv.y * p_rows, 0.5, p_rows - 0.5) + float(p_block) * p_rows;
	return textureLod(ground_wet_map, vec2(uv.x, v / float(p_ts.y)), 0.0);
}
// The wet map's blocks: the fine lattice, then the far one (texel 1's tag 3.5), the cracks (texel 2's 4.5), the
// puddle ice (texel 3's 5.5), the mud on plants (texel 4's 6.5; GrassField3D reads it), fresh deposits (texel 5's
// 7.5), the salt crust (texel 6's 8.5) and the sand share (texel 7's 9.5), each there only when tagged.
int ground_wet_blocks(ivec2 p_ts) {
	int b = 1;
	for (int k = 1; k < 8; k++) {
		if (p_ts.x > k && abs(texelFetch(ground_wet_map, ivec2(k, p_ts.y - 1), 0).w - (2.5 + float(k))) < 0.01) {
			b++;
		}
	}
	return b;
}
vec3 ground_wet_at(vec3 p_world, vec3 p_normal) {
	ivec2 ts = textureSize(ground_wet_map, 0);
	if (ts.y < 2) {
		return vec3(0.0);
	}
	vec4 r = texelFetch(ground_wet_map, ivec2(0, ts.y - 1), 0);
	// r.w tags a published map (2.5): the global's default texture must not read as a wet square.
	if (abs(r.w - 2.5) > 0.01) {
		return vec3(0.0);
	}
	vec4 rf = ts.x > 1 ? texelFetch(ground_wet_map, ivec2(1, ts.y - 1), 0) : vec4(0.0);
	bool far = abs(rf.w - 3.5) < 0.01;
	float rows = float((ts.y - 1) / ground_wet_blocks(ts));
	vec4 wn = ground_wet_block(p_world.xz, r, 0, ts, rows);
	vec4 wf = far ? ground_wet_block(p_world.xz, rf, 1, ts, rows) : vec4(0.0);
	vec3 w = vec3(mix(wf.xy, wn.xy, wn.w), wn.z * wn.w);
	// G is the saturation; the standing film is classified here, after filtering, so its edge runs smoothly between
	// the lattice's points.
	return vec3(clamp(w.x, 0.0, 1.0) * smoothstep(-0.6, 0.2, p_normal.y), smoothstep(0.95, 1.0, w.y) * smoothstep(0.35, 0.7, p_normal.y), clamp(w.z, 0.0, 1.0));
}
// Desiccation cracks (docs/ideas/mud.md, stage 2b), the same lines in material.cpp and scene_raytracing_raygen.glsl.
// Drying clay cracks into plates whose size follows the drying layer's thickness (Groisman and Kaplan 1994). The
// cracks come in generations (Bohn, Pauchard and Couder 2005, "Hierarchical crack pattern as formed by successive
// domain divisions"): the first ones meet at about 120 degrees and part the layer into large domains; each domain
// then splits across its long axis, the new crack meeting the old ones at right angles (T junctions), and the
// halves split again, each generation narrower and shallower than the one before. Wetting and drying again moves
// the junctions towards 120 degrees and the plates towards hexagons (Goehring et al. 2010, "Evolving mud-crack
// patterns"). The plates' rims curl up as their top dries and shrinks first (Allen 1986).
// Here: the first generation is the Voronoi cells of a jittered hexagonal lattice (Quilez's two-pass border
// distance); the second a line through each cell's seed towards its nearest neighbour, so across the cell's long
// axis and square to the edge it shares with that neighbour; the third, in each half, a line square to the second
// that may end short of the far edge, tapering out. The pattern meanders (a smooth warp) and its width wanders.
vec2 ground_crack_hash(ivec2 p_c, uint p_salt) {
	uint h = (uint(p_c.x) * 73856093u) ^ (uint(p_c.y) * 19349663u) ^ (p_salt * 83492791u);
	h ^= h >> 16u;
	h *= 0x7feb352du;
	h ^= h >> 15u;
	h *= 0x846ca68bu;
	h ^= h >> 16u;
	return vec2(float(h & 0xffffu), float(h >> 16u)) / 65535.0;
}
vec2 ground_crack_seed(ivec2 p_c, float p_jitter) {
	// Lattice basis (1, 0), (0.5, 0.866): hexagonal plates at no jitter.
	return vec2(float(p_c.x) + 0.5 * float(p_c.y), 0.8660254 * float(p_c.y)) + p_jitter * (ground_crack_hash(p_c, 0u) - 0.5);
}
// A smooth value noise in 0..1 (two channels).
vec2 ground_crack_noise(vec2 p_p, uint p_salt) {
	ivec2 i = ivec2(floor(p_p));
	vec2 f = fract(p_p);
	f = f * f * (3.0 - 2.0 * f);
	vec2 a = ground_crack_hash(i, p_salt);
	vec2 b = ground_crack_hash(i + ivec2(1, 0), p_salt);
	vec2 c = ground_crack_hash(i + ivec2(0, 1), p_salt);
	vec2 d = ground_crack_hash(i + ivec2(1, 1), p_salt);
	return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
}
// The cracks near a point: per generation (x, y, z) the distance (m) to it, its width and depth (m), and the
// direction (xz) in which the distance grows; and the rims' curl (height m, reach m).
struct GroundCracks {
	vec3 dist;
	vec3 width;
	vec3 depth;
	vec2 dir1;
	vec2 dir2;
	vec2 dir3;
	float curl;
	float reach;
	float scale; // the first generation's domain size, m
};
// p_c: the crack state (opening 0..1, plate size m, regularity 0..1, crust 0..1 or negative while damp).
GroundCracks ground_cracks(vec2 p_xz, vec4 p_c) {
	GroundCracks g;
	float reg = clamp(p_c.z, 0.0, 1.0);
	float open = clamp(p_c.x, 0.0, 1.0);
	float thick = 0.25 * p_c.y;
	// A silt skin (mud round 15.1, its share sent as a negative regularity by the ground's crack state). Its plates
	// are some ten times the layer across, so thick here is 2.5 layers. It shrinks more (fresh slurry), cracks
	// through the layer only, and its plates curl up at their edges well into the plate (mud curls, Allen 1986).
	float skin = clamp(-p_c.z, 0.0, 1.0);
	// The first generation's domains: two to three plates across, one as the cycles make them hexagons.
	float s1 = p_c.y * mix(2.4, 1.1, reg);
	vec2 q = p_xz / s1;
	q += 0.22 * (ground_crack_noise(q * 0.8, 5u) - 0.5) + 0.025 * (ground_crack_noise(q * 6.0, 6u) - 0.5);
	float jit = mix(0.9, 0.25, reg);
	// The nearest seed, then the distance to the cell's border and the nearest neighbour's direction.
	vec2 l = vec2(q.x - q.y * 0.57735027, q.y * 1.1547005);
	ivec2 c = ivec2(floor(l));
	vec2 best = vec2(0.0);
	ivec2 id = c;
	float bd = 1e9;
	for (int j = -1; j <= 2; j++) {
		for (int i = -1; i <= 2; i++) {
			ivec2 k = c + ivec2(i, j);
			vec2 r = ground_crack_seed(k, jit) - q;
			float d = dot(r, r);
			if (d < bd) {
				bd = d;
				best = r;
				id = k;
			}
		}
	}
	float e1 = 1e9;
	vec2 n1 = vec2(1.0, 0.0);
	vec2 nn = vec2(1.0, 0.0);
	float nnd = 1e9;
	for (int j = -2; j <= 2; j++) {
		for (int i = -2; i <= 2; i++) {
			ivec2 k = id + ivec2(i, j);
			if (all(equal(k, id))) {
				continue;
			}
			vec2 dr = ground_crack_seed(k, jit) - q - best;
			float dl = dot(dr, dr);
			if (dl > 1e-8) {
				vec2 dn = dr * inversesqrt(dl);
				float e = dot(best + 0.5 * dr, dn);
				if (e < e1) {
					e1 = e;
					n1 = dn;
				}
				if (dl < nnd) {
					nnd = dl;
					nn = dn;
				}
			}
		}
	}
	vec2 x = -best; // from the seed, in domain units
	vec2 h2 = ground_crack_hash(id, 2u);
	vec2 h3 = ground_crack_hash(id, 3u);
	// Second generation: along the nearest neighbour's direction, turned and shifted a little.
	float a2 = (h2.y - 0.5) * 0.4;
	vec2 u2 = vec2(nn.x * cos(a2) - nn.y * sin(a2), nn.x * sin(a2) + nn.y * cos(a2));
	vec2 v2 = vec2(-u2.y, u2.x);
	float t2 = dot(x, v2) - (h2.x - 0.5) * 0.16;
	bool split2 = h2.x * 0.7 + h2.y * 0.3 < 0.92 - 0.75 * reg;
	// Third generation, in this half: square to the second, from it outwards, ending at a length of its own.
	float side = t2 >= 0.0 ? 1.0 : 0.0;
	vec2 h3s = side > 0.5 ? h3 : ground_crack_hash(id, 4u);
	float t3 = dot(x, u2) - (h3s.x - 0.5) * 0.5;
	float len3 = mix(0.25, 0.9, h3s.y);
	// A silt skin's plates are small and thin: they split across, rim to rim, and do not grow the short spurs.
	bool split3 = split2 && skin < 0.5 && h3s.x * 0.5 + h3s.y * 0.5 < 0.75 - 0.65 * reg;
	// Widths: the layer's shrinkage (8%, Peron et al. 2009 for clays) shared out over the generations, which open
	// in turn as the layer dries; each wanders along its length.
	float strain = mix(0.08, 0.12, skin) * s1;
	vec2 wander = ground_crack_noise(q * 3.0, 7u);
	g.width = vec3(0.5 * smoothstep(0.0, 0.5, open), 0.3 * smoothstep(0.3, 0.8, open), 0.17 * smoothstep(0.6, 1.0, open)) * strain;
	g.width *= vec3(0.55 + 0.9 * wander.x, 0.55 + 0.9 * wander.y, 0.5 + wander.x);
	g.width.z *= smoothstep(len3, 0.55 * len3, abs(t2)); // the tip tapers out
	g.depth = thick * mix(1.0, 0.4, skin) * vec3(1.0, 0.75, 0.45) * clamp(4.0 * open, 0.0, 1.0);
	g.dist = vec3(max(e1, 0.0), split2 ? abs(t2) : 1e3, split3 && abs(t2) < len3 ? abs(t3) : 1e3) * s1;
	g.dir1 = -n1;
	g.dir2 = t2 >= 0.0 ? v2 : -v2;
	g.dir3 = t3 >= 0.0 ? u2 : -u2;
	g.curl = max(p_c.w, 0.0) * open * mix(0.35, 0.5, skin) * thick;
	g.reach = mix(0.06, 0.18, skin) * s1;
	g.scale = s1;
	return g;
}
// The surface's offset at the cracks seen through a footprint p_fw (m) wide: (height m, its slope x, z, the share of
// the footprint that is crack). A crack narrower than the footprint spreads into a dip of the same volume as wide
// as the footprint (a box filter), and the curl likewise; so the mesh takes the cracks its spacing carries, the
// shading those it does not.
vec4 ground_crack_height(GroundCracks p_g, float p_fw) {
	float fw = max(p_fw, 1e-4);
	float h = 0.0;
	vec2 slope = vec2(0.0);
	float cover = 0.0;
	// The rims' curl: each crack lifts the plate's edge beside it over a short reach; joined as a smooth union
	// (1 - the product of what each leaves flat), so the plate's middle stays flat with no crease where the
	// nearest crack changes.
	float reach = max(p_g.reach, 0.5 * fw);
	float flat_all = 1.0;
	float fl[3];
	vec2 fg[3];
	for (int k = 0; k < 3; k++) {
		float d = k == 0 ? p_g.dist.x : (k == 1 ? p_g.dist.y : p_g.dist.z);
		float w = k == 0 ? p_g.width.x : (k == 1 ? p_g.width.y : p_g.width.z);
		float dp = k == 0 ? p_g.depth.x : (k == 1 ? p_g.depth.y : p_g.depth.z);
		vec2 dir = k == 0 ? p_g.dir1 : (k == 1 ? p_g.dir2 : p_g.dir3);
		fl[k] = 1.0;
		fg[k] = vec2(0.0);
		if (w <= 0.0) {
			continue;
		}
		// The rim beside it: e beyond the crack's edge.
		// A crack lifts its rims only once it has opened a few millimetres (a tapering tip lifts none).
		float e = max(d - 0.5 * w, 0.0);
		float x = exp(-e / reach) * smoothstep(0.0, 0.005, w);
		fl[k] = 1.0 - x;
		fg[k] = d > 0.5 * w ? dir * (x / reach) : vec2(0.0); // the slope of (1 - x)
		flat_all *= fl[k];
		float hw = 0.5 * max(w, fw);
		float deep = dp * min(w / fw, 1.0);
		if (d < hw) {
			// Steep walls over the outer third of the half width, a rounded floor.
			float t = 1.0 - d / hw;
			float s = smoothstep(0.0, 0.35, t);
			float hk = -deep * s;
			if (hk < h) {
				h = hk;
				float ds = t < 0.35 ? 6.0 * (t / 0.35) * (1.0 - t / 0.35) / 0.35 : 0.0;
				slope = dir * (deep * ds / hw);
			}
			cover = max(cover, min(w / fw, 1.0) * (t < 0.35 ? s : 1.0));
		}
	}
	// A footprint wider than a fraction of a domain spans whole plates: their mean, flat, with the cracks' mean
	// share. The curled rims are wider than the cracks: they go on into footprints up to a few reaches wide, so a
	// mesh that cannot carry the slots still carries the dished plates.
	// The slots and the curled rims add: the rim rises from the plate to the slot's lip and the slot cuts down from
	// there, so a coarse footprint sees a dip between two lifted lips (each plate a shallow dish) and no step where
	// the slot's half width ends.
	float fade = 1.0 - smoothstep(0.04 * p_g.scale, 0.12 * p_g.scale, fw);
	float curl_fade = 1.0 - smoothstep(p_g.reach, 3.0 * p_g.reach, fw);
	float keep = max(fade, curl_fade);
	h *= keep;
	slope *= keep;
	if (p_g.curl > 0.0) {
		float c = p_g.curl * (p_g.reach / reach) * keep;
		h += c * (1.0 - flat_all);
		vec2 g = fg[0] * fl[1] * fl[2] + fg[1] * fl[0] * fl[2] + fg[2] * fl[0] * fl[1];
		slope -= c * g;
	}
	float mean = clamp(dot(p_g.width, vec3(1.0)) * 2.0 / max(p_g.scale, 1e-4), 0.0, 1.0);
	return vec4(h, slope, mix(mean, cover, fade));
}
// The crack state at p_xz: the wet map's crack block (GroundSurface3D::_wet_publish()); 0 where none.
vec4 ground_crack_state(vec2 p_xz) {
	ivec2 ts = textureSize(ground_wet_map, 0);
	if (ts.x < 3 || ts.y < 2) {
		return vec4(0.0);
	}
	vec4 r = texelFetch(ground_wet_map, ivec2(0, ts.y - 1), 0);
	if (abs(r.w - 2.5) > 0.01 || abs(texelFetch(ground_wet_map, ivec2(2, ts.y - 1), 0).w - 4.5) > 0.01) {
		return vec4(0.0);
	}
	int far = abs(texelFetch(ground_wet_map, ivec2(1, ts.y - 1), 0).w - 3.5) < 0.01 ? 1 : 0;
	return ground_wet_block(p_xz, r, 1 + far, ts, float((ts.y - 1) / ground_wet_blocks(ts)));
}
// The ice at p_xz (rounds 7 and 9): the wet map's ice block, after the fine, far and crack ones (puddle ice's
// thickness m, its broken share; needle ice's height m, the loose crumbs its thaw left); 0 where none.
vec4 ground_ice_state(vec2 p_xz) {
	ivec2 ts = textureSize(ground_wet_map, 0);
	if (ts.x < 4 || ts.y < 2) {
		return vec4(0.0);
	}
	vec4 r = texelFetch(ground_wet_map, ivec2(0, ts.y - 1), 0);
	if (abs(r.w - 2.5) > 0.01 || abs(texelFetch(ground_wet_map, ivec2(3, ts.y - 1), 0).w - 5.5) > 0.01) {
		return vec4(0.0);
	}
	int at = 1;
	for (int k = 1; k < 3; k++) {
		at += abs(texelFetch(ground_wet_map, ivec2(k, ts.y - 1), 0).w - (2.5 + float(k))) < 0.01 ? 1 : 0;
	}
	return ground_wet_block(p_xz, r, at, ts, float((ts.y - 1) / ground_wet_blocks(ts)));
}
// A fresh deposit at p_xz (a debris fan, mud round 13): the wet map's last block, x its cover (0..1), yzw its linear
// colour (the flow's ash and char); 0 where none.
vec4 ground_deposit_state(vec2 p_xz) {
	ivec2 ts = textureSize(ground_wet_map, 0);
	if (ts.x < 6 || ts.y < 2) {
		return vec4(0.0);
	}
	vec4 r = texelFetch(ground_wet_map, ivec2(0, ts.y - 1), 0);
	if (abs(r.w - 2.5) > 0.01 || abs(texelFetch(ground_wet_map, ivec2(5, ts.y - 1), 0).w - 7.5) > 0.01) {
		return vec4(0.0);
	}
	int b = ground_wet_blocks(ts);
	int salt = ts.x > 6 && abs(texelFetch(ground_wet_map, ivec2(6, ts.y - 1), 0).w - 8.5) < 0.01 ? 1 : 0;
	int sand = ts.x > 7 && abs(texelFetch(ground_wet_map, ivec2(7, ts.y - 1), 0).w - 9.5) < 0.01 ? 1 : 0;
	return ground_wet_block(p_xz, r, b - 1 - salt - sand, ts, float((ts.y - 1) / b));
}
// The salt crust at p_xz (GroundSurface3D salt_crusts): the wet map's last block (texel 6's tag 8.5), 0 to 1; 0 where none.
float ground_salt_state(vec2 p_xz) {
	ivec2 ts = textureSize(ground_wet_map, 0);
	if (ts.x < 7 || ts.y < 2) {
		return 0.0;
	}
	vec4 r = texelFetch(ground_wet_map, ivec2(0, ts.y - 1), 0);
	if (abs(r.w - 2.5) > 0.01 || abs(texelFetch(ground_wet_map, ivec2(6, ts.y - 1), 0).w - 8.5) > 0.01) {
		return 0.0;
	}
	int b = ground_wet_blocks(ts);
	int sand = ts.x > 7 && abs(texelFetch(ground_wet_map, ivec2(7, ts.y - 1), 0).w - 9.5) < 0.01 ? 1 : 0;
	return ground_wet_block(p_xz, r, b - 1 - sand, ts, float((ts.y - 1) / b)).x;
}
// The sand's share at p_xz (GroundSurface3D's cells: sand, not under litter): the wet map's last block (texel 7's tag
// 9.5), 0 to 1; 0 where none.
float ground_sand_share(vec2 p_xz) {
	ivec2 ts = textureSize(ground_wet_map, 0);
	if (ts.x < 8 || ts.y < 2) {
		return 0.0;
	}
	vec4 r = texelFetch(ground_wet_map, ivec2(0, ts.y - 1), 0);
	if (abs(r.w - 2.5) > 0.01 || abs(texelFetch(ground_wet_map, ivec2(7, ts.y - 1), 0).w - 9.5) > 0.01) {
		return 0.0;
	}
	int b = ground_wet_blocks(ts);
	return clamp(ground_wet_block(p_xz, r, b - 1, ts, float((ts.y - 1) / b)).x, 0.0, 1.0);
}
// Salt polygons (the crust buckles into plates some 10 cm across with raised rims, Lasser et al. 2023): a Voronoi
// lattice in cell units, x the distance to the cell's edge (cell units), y the cell's random 0..1.
vec2 ground_salt_cells(vec2 p_p) {
	vec2 ip = floor(p_p);
	vec2 fp = p_p - ip;
	float d1 = 8.0;
	float d2 = 8.0;
	vec2 id = ip;
	for (int j = -1; j <= 1; j++) {
		for (int i = -1; i <= 1; i++) {
			vec2 g = vec2(float(i), float(j));
			uvec2 q = uvec2(ivec2(ip + g) + ivec2(32768));
			uint h = (q.x * 1597334677u) ^ (q.y * 3812015801u);
			h = (h ^ (h >> 16u)) * 2246822519u;
			h ^= h >> 13u;
			vec2 o = vec2(float(h & 0xffffu), float(h >> 16u)) / 65535.0;
			vec2 r = g + 0.15 + 0.7 * o - fp;
			float d = dot(r, r);
			if (d < d1) {
				d2 = d1;
				d1 = d;
				id = ip + g;
			} else if (d < d2) {
				d2 = d;
			}
		}
	}
	uvec2 q = uvec2(ivec2(id) + ivec2(32768));
	uint h = (q.x * 2654435761u) ^ (q.y * 2246822519u);
	h = (h ^ (h >> 15u)) * 2654435761u;
	return vec2(0.5 * (sqrt(d2) - sqrt(d1)), float(h >> 8u) / 16777215.0);
}
// A salt crust (efflorescence) round still water in a dry climate: the salts the fringe's water leaves as it
// evaporates, white and matte in patches that join as the crust thickens (playa crusts' albedo about 0.5 to 0.7,
// Nield et al. 2015). The same lines in scene_raytracing_raygen.glsl.
// p_fp: the pixel's footprint in metres (0 for full detail): past about a plate the plates give way to their share.
void ground_salt_apply(vec3 p_world, float p_normal_y, float p_fp, inout vec3 r_albedo, inout float r_roughness) {
	float c = ground_salt_state(p_world.xz);
	if (c <= 0.0) {
		return;
	}
	// Thicker and thinner along the shore (1.5 m), in patches (35 and 9 cm) of polygonal plates 10 cm across, whole
	// plates crusted or bare, with whiter raised rims; a thin bloom under the crusts: off-white, never the snow's white.
	vec2 p = p_world.xz;
	float ce = c * mix(0.35, 1.0, ground_ripple_vn(p / 1.5, 23u));
	float nz = 0.6 * ground_ripple_vn(p / 0.35, 21u) + 0.4 * ground_ripple_vn(p / 0.09, 22u);
	float up = smoothstep(0.3, 0.8, p_normal_y);
	float share = smoothstep(1.0 - ce, 1.35 - ce, nz);
	vec2 cell = ground_salt_cells(p / 0.1);
	float plate = step(cell.y, share) * (0.85 + 0.15 * (1.0 - smoothstep(0.0, 0.08, cell.x)));
	float cover = mix(plate, 0.9 * share, smoothstep(0.03, 0.1, p_fp)) * up;
	r_albedo = mix(r_albedo, vec3(0.56, 0.53, 0.48), max(0.75 * cover, 0.15 * ce * up));
	r_roughness = mix(r_roughness, 0.92, min(cover, 1.0));
	// The cracks between the plates, a few millimetres wide, showing the damp sand under them (gone past a few mm
	// a pixel, where their share is in the plates' mix).
	// Plate by plate a little whiter or greyer; the cracks open and close along their length.
	float gap = 0.05 * ground_ripple_vn(p / 0.04, 25u);
	float near = (1.0 - smoothstep(0.004, 0.012, p_fp)) * step(cell.y, share) * up;
	r_albedo *= 1.0 + near * (0.12 * fract(cell.y * 17.0) - 0.06 - 0.25 * (1.0 - smoothstep(gap, gap + 0.02, cell.x)));
}
// The patch's surface with its standing water and its cracks (the cracks the mesh's spacing can carry).
float ground_deform_top(vec2 p_xz) {
	vec4 d = ground_deform_sample(p_xz);
	float h = textureLod(ground_deform_height, (p_xz - ground_deform_height_rect.xy) / ground_deform_height_rect.zw, 0.0).r - d.r + max(d.g, 0.0);
	vec4 cs = ground_crack_state(p_xz);
	if (cs.x > 0.0 && cs.y > 0.0) {
		float e = max(mix(ground_deform_rect.w, ground_deform_near_rect.w, ground_deform_near_weight(p_xz)), 1e-3);
		// Filtered to the mesh's Nyquist: one and a half vertex spacings.
		h += ground_crack_height(ground_cracks(p_xz, cs), 1.5 * e).x;
	}
	return h;
}
// Standing water over the deformed ground (docs/ideas/mud.md, stage 2), the same lines in material.cpp and
// scene_raytracing_raygen.glsl: (albedo factor, share that is water, water's roughness, 0) at a depth (m) over
// ground with pore water p_wet, the water carrying p_mud kg/m3 of clay (mud round 3: churned up by tyres and feet).
vec4 ground_water_look(float p_depth, float p_wet, float p_mud) {
	// A film reads as water once it covers the grains' relief (half a millimetre), whole by 2 mm.
	float cover = smoothstep(0.0003, 0.002, p_depth);
	// Thinner, it already glistens: a seepage sheet a few hundredths of a millimetre deep fills the pores between
	// the top grains and its surface is smooth (Lagarde 2013's accumulated water), though the grains still show.
	// Fully a mirror only from most of a millimetre: a sheet of a tenth of one between rills is wet sand with a
	// sheen, so the water in the channels, deepening across them, reads as the brightest and their banks round off
	// (from 0.3 mm the whole sheet was one mirror, the dry ridges cut out of it as flat-sided steps).
	float gloss = smoothstep(0.00004, 0.0008, p_depth);
	// The bed under it is soaked (Lagarde 2013, porosity 0.6: albedo 0.52), less what its pore water already took.
	float soak = mix(1.0, 0.52, cover * (1.0 - clamp(p_wet, 0.0, 1.0)));
	// Rut water carries clay: it hides the bed within a centimetre or so (Beer-Lambert down and back up, an
	// e-folding depth of 1 cm, water with a few grams of clay a litre) and scatters back a darker soil colour.
	// Stirred, it carries more: the attenuation grows with the clay (Beer-Lambert in the concentration), so at some
	// 40 kg/m3 it hides the bed under a millimetre.
	float murk = 1.0 - exp(-2.0 * p_depth * (3.0 + max(p_mud, 0.0)) / 0.03);
	// Thick with clay it no longer shows the soaked bed darker: it scatters back the clay's own colour (the dry
	// ground's, a little darker: the pore water's darkening, Lagarde's 0.52 with p_wet of it already applied, undone),
	// milky brown, as the slurry it is.
	float slurry = max(p_mud, 0.0) / (max(p_mud, 0.0) + 30.0);
	float bed = soak * mix(1.0, 0.75, murk * cover);
	float clay = 0.8 / mix(1.0, 0.52, clamp(p_wet, 0.0, 1.0));
	return vec4(mix(bed, clay, slurry * murk * cover), cover, 0.03, gloss);
}
// Flowing water (docs/ideas/sand.md, flowing rills): the sheet's surface carries small ripples that the flow
// sweeps downstream, drawn as a flow map does (Vlachos 2010, Water Flow in Portal 2): a ripple pattern advected by
// the water's velocity over a one-second cycle, two copies half a cycle apart cross-faded so neither's reset shows.
// The velocity is the shallow water's own, by Manning (n 0.025, as the GPU's water) from the depth and the surface's
// slope (its normal): downhill, d^(2/3) sqrt(S) / n. The same lines are in material.cpp and
// scene_raytracing_raygen.glsl.
vec2 ground_flow_grad(vec2 p_cell) {
	uvec2 q = uvec2(ivec2(floor(p_cell)) + ivec2(1 << 20));
	uint h = (q.x * 1597334677u) ^ (q.y * 3812015801u);
	h ^= h >> 16u;
	h *= 0x7feb352du;
	h ^= h >> 15u;
	h *= 0x846ca68bu;
	h ^= h >> 16u;
	float a = float(h) * (6.2831853 / 4294967296.0);
	return vec2(cos(a), sin(a));
}
// Gradient noise and its slope, p in cells (quintic fade).
vec3 ground_flow_noise(vec2 p) {
	vec2 i = floor(p);
	vec2 f = p - i;
	vec2 u = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
	vec2 du = 30.0 * f * f * (f * (f - 2.0) + 1.0);
	vec2 ga = ground_flow_grad(i);
	vec2 gb = ground_flow_grad(i + vec2(1.0, 0.0));
	vec2 gc = ground_flow_grad(i + vec2(0.0, 1.0));
	vec2 gd = ground_flow_grad(i + vec2(1.0, 1.0));
	float va = dot(ga, f);
	float vb = dot(gb, f - vec2(1.0, 0.0));
	float vc = dot(gc, f - vec2(0.0, 1.0));
	float vd = dot(gd, f - vec2(1.0, 1.0));
	float k = va - vb - vc + vd;
	float v = va + u.x * (vb - va) + u.y * (vc - va) + u.x * u.y * k;
	vec2 d = ga + u.x * (gb - ga) + u.y * (gc - ga) + u.x * u.y * (ga - gb - gc + gd) + du * (u.yx * k + vec2(vb, vc) - va);
	return vec3(v, d);
}
// The ripples' slope (d/dx, d/dz) on water p_depth deep (m) whose surface normal is p_n (world), at time p_t (s);
// p_fp is the pixel's footprint (m): ripples finer than two pixels fade out rather than alias.
vec2 ground_water_flow(vec2 p_xz, vec3 p_n, float p_depth, float p_t, float p_fp) {
	float s = length(p_n.xz) / max(p_n.y, 0.2);
	float speed = min(pow(max(p_depth, 0.0), 2.0 / 3.0) * sqrt(s) / 0.025, 1.5);
	// Ripples stand up once the sheet runs (a few cm/s); still water stays a mirror.
	float run = smoothstep(0.03, 0.25, speed);
	if (run <= 0.0 || s < 1e-4) {
		return vec2(0.0);
	}
	vec2 dir = p_n.xz / length(p_n.xz);
	vec2 v = dir * speed;
	// Stretched across the flow, as the small transverse ripples on sheet flow are: cells twice as long across.
	vec2 side = vec2(-dir.y, dir.x);
	float ph0 = fract(p_t);
	float ph1 = fract(p_t + 0.5);
	float w0 = 1.0 - abs(2.0 * ph0 - 1.0);
	vec2 slope = vec2(0.0);
	for (int o = 0; o < 2; o++) {
		// Wavelengths 2 cm and 7 mm, heights a twentieth of them.
		float l = o == 0 ? 0.02 : 0.007;
		float fade = 1.0 - smoothstep(0.25 * l, 0.5 * l, p_fp);
		if (fade <= 0.0) {
			continue;
		}
		for (int k = 0; k < 2; k++) {
			float ph = k == 0 ? ph0 : ph1;
			float w = k == 0 ? w0 : 1.0 - w0;
			vec2 q = p_xz - v * ph;
			vec2 c = vec2(dot(q, dir), 0.5 * dot(q, side)) / l + vec2(17.0 * float(k) + 5.0 * float(o), 31.0 * float(k));
			vec3 n = ground_flow_noise(c);
			// Back from the stretched cells to world: d/d(along) = n.y / l, d/d(across) = 0.5 n.z / l.
			slope += w * fade * 0.05 * (dir * n.y + side * 0.5 * n.z);
		}
	}
	return slope * run;
}
// Puddle ice (docs/ideas/mud.md, round 7), the same lines in material.cpp and scene_raytracing_raygen.glsl.
// The Voronoi cells of p (in cells, Worley 1996): x about the distance to the nearest edge (half of F2 - F1), yz
// the nearest site's two hashes (0..1), w the distance to that site.
vec4 ground_ice_cells(vec2 p) {
	vec2 i = floor(p);
	vec2 f = p - i;
	float d1 = 8.0;
	float d2 = 8.0;
	vec2 h1 = vec2(0.0);
	for (int y = -1; y <= 1; y++) {
		for (int x = -1; x <= 1; x++) {
			vec2 c = vec2(float(x), float(y));
			vec2 g = ground_flow_grad(i + c);
			vec2 g2 = ground_flow_grad(i + c + vec2(311.0, 173.0));
			vec2 o = c + 0.5 + 0.4 * g * (0.5 + 0.5 * g2.x) - f;
			float d = dot(o, o);
			if (d < d1) {
				d2 = d1;
				d1 = d;
				h1 = 0.5 + 0.5 * g2;
			} else if (d < d2) {
				d2 = d;
			}
		}
	}
	return vec4(0.5 * (sqrt(d2) - sqrt(d1)), h1, sqrt(d1));
}
// Ice p_h thick (m) over a puddle p_depth deep, p_broken of it broken into plates, seen with a footprint of p_fp (m):
// (the share that is white, the share that is ice, its roughness, 0); r_slope the tilt of a broken plate. A puddle
// freezes from its rim in: there the ice reaches the bed (and the water under it drains or freezes out its air), so
// the rim is milky white with trapped bubbles, the middle clear and dark over the water (black ice). The surface is
// not a mirror: frozen ripples and rime frost it a little. Broken, the ice lies in tilted plates (larger the thicker
// it is) with white fractured edges and open water between them.
vec4 ground_ice_look(vec2 p_xz, float p_h, float p_depth, float p_broken, float p_fp, out vec2 r_slope) {
	r_slope = vec2(0.0);
	float ice = smoothstep(0.0003, 0.001, p_h);
	if (ice <= 0.0) {
		return vec4(0.0);
	}
	// Frozen to the bed (the rim), and a ragged edge to that zone.
	float n = ground_flow_noise(p_xz / 0.12 + vec2(41.0, 7.0)).x;
	float through = smoothstep(0.55, 0.95, p_h / max(p_depth, 1e-4) + 0.3 * n);
	// Bubbles: dots of 1 to 3 mm on a 1.5 cm grid, crowded where it froze through, sparse in the clear ice; past a
	// couple of millimetres a pixel they average out.
	vec4 bc = ground_ice_cells(p_xz / 0.015);
	float br = 0.0007 + 0.0015 * bc.z;
	float dense = mix(0.08, 0.9, through);
	float dot_ = step(bc.y, dense) * (1.0 - smoothstep(br, br + p_fp, bc.w * 0.015));
	float avg = dense * 3.14159 * br * br / (0.015 * 0.015);
	float bubbles = mix(dot_, avg, smoothstep(0.002, 0.006, p_fp));
	float milk = clamp(0.75 * through + 0.6 * bubbles * (1.0 - 0.5 * through) + 0.06, 0.0, 0.9);
	// Frozen ripples: a gentle relief that breaks the mirror.
	vec3 rip = ground_flow_noise(p_xz / 0.05 + vec2(3.0, 19.0));
	r_slope = 0.04 * rip.yz;
	float s = clamp(0.06 + 2.0 * p_h, 0.06, 0.25);
	vec4 pc = ground_ice_cells(p_xz / s);
	// Broken where the load went through (the share past 0.4): the lattice's smooth falloff leaves no stray plates.
	float brk = step(pc.y, (p_broken - 0.4) / 0.6);
	float pe = pc.x * s;
	float gap = 0.003 + 0.004 * pc.z;
	float open = brk * (1.0 - smoothstep(gap, gap + p_fp, pe));
	float rim = brk * (1.0 - smoothstep(gap, gap + 0.012 + p_fp, pe)) * (1.0 - open);
	// Broken plates tip: one edge sinks, the other rises from the water.
	r_slope += brk * (1.0 - open) * 0.35 * vec2(pc.z - 0.5, fract(pc.y * 7.31) - 0.5);
	float cover = ice * (1.0 - open);
	float white = cover * clamp(milk + 0.5 * rim, 0.0, 0.9);
	return vec4(white, cover, mix(0.12, 0.45, white / max(cover, 1e-3)), 0.0);
}
// The crust's tear field at p_xz (in units of 5 cm), warped by noise at two scales so the tears wander and nothing
// repeats.
vec2 ground_needle_q(vec2 p_xz) {
	vec2 w = vec2(ground_flow_noise(p_xz / 0.9 + vec2(13.0, 71.0)).x, ground_flow_noise(p_xz / 0.9 + vec2(97.0, 29.0)).x);
	vec2 w2 = vec2(ground_flow_noise(p_xz / 0.17 + vec2(3.0, 41.0)).x, ground_flow_noise(p_xz / 0.17 + vec2(59.0, 7.0)).x);
	// A finer jitter a centimetre or so across: torn soil breaks jagged, not in smooth curves.
	vec2 w3 = vec2(ground_flow_noise(p_xz / 0.012 + vec2(11.0, 83.0)).x, ground_flow_noise(p_xz / 0.012 + vec2(37.0, 19.0)).x);
	return p_xz / 0.05 + 1.6 * w + 0.5 * w2 + 0.12 * w3;
}
// Needle ice (docs/ideas/mud.md, round 9), the same lines in material.cpp and scene_raytracing_raygen.glsl. Ice
// needles p_h tall (m) stand upright under a crust of soil they lifted (Outcalt 1971; Lawler 1988). The crust stays
// whole over most of the ground, a lumpy skin; in patches it tears open along meandering lines (where it lifted most
// unevenly), and in the tears, lens-shaped and up to about a third of the needles' height wide, the needles show
// side-on: bright upright columns about a millimetre apart, with the crust's dark underside over them. After the
// thaw the crust lies as loose crumbs (p_loose) a few millimetres across. Returns (the share that is needle ice
// showing, the soil's albedo factor, the crumbs' weight for a rough matte surface, 0); r_slope the crust's lumps and
// the crumbs' tilt.
vec4 ground_needle_look(vec2 p_xz, float p_h, float p_loose, float p_fp, out vec2 r_slope) {
	r_slope = vec2(0.0);
	float lift = smoothstep(0.002, 0.015, p_h);
	// The tears: where a warped noise crosses zero (meandering, branching lines, no cells to repeat), its distance
	// from the line its value over its slope; open only in patches about half a metre across.
	vec2 q = ground_needle_q(p_xz);
	vec3 n = ground_flow_noise(q * 0.7);
	float e = abs(n.x) / max(length(n.yz) * 0.7 / 0.05, 1.0);
	float tear = lift * smoothstep(0.05, 0.45, ground_flow_noise(p_xz / 0.45 + vec2(31.0, 11.0)).x);
	// The opening swells and pinches along its line.
	float along = clamp(0.5 + 0.9 * ground_flow_noise(p_xz / 0.03 + vec2(7.0, 3.0)).x, 0.0, 1.0);
	float gw = tear * p_h * (0.05 + 0.35 * along);
	float far_ = smoothstep(0.003, 0.02, p_fp);
	float gap = gw > 1e-5 ? 1.0 - smoothstep(gw, gw + p_fp, e) : 0.0;
	// In the tear the needles stand side-on: columns about a millimetre apart (each its own brightness), averaging
	// out past a millimetre or two a pixel; the outer fifth of the opening is the crust's dark underside.
	vec4 col = ground_ice_cells(p_xz / 0.0012 + vec2(17.0, 5.0));
	float cols = mix(0.35 + 0.65 * smoothstep(0.25, 0.05, col.x) * (0.6 + 0.4 * col.y), 0.6, smoothstep(0.0008, 0.003, p_fp));
	float under = 1.0 - smoothstep(0.6, 0.85, e / max(gw, 1e-5));
	float white = gap * cols * under;
	// Past a few millimetres a pixel it averages out to its share of the area.
	white = mix(white, tear * clamp(0.3 * p_h / 0.05, 0.0, 0.25) * 0.6, far_);
	float shadow = gap * (1.0 - under);
	// The crust's lumps a few centimetres across; beside a tear its edges curl up away from the opening.
	vec3 lump = ground_flow_noise(p_xz / 0.035 + vec2(23.0, 2.0));
	vec2 away = sign(n.x) * normalize(n.yz + 1e-6);
	float edge = tear * (1.0 - gap) * (1.0 - smoothstep(gw, gw + 0.01, e));
	r_slope = lift * (1.0 - gap) * 0.1 * lump.yz - 0.3 * edge * away;
	vec4 k = ground_ice_cells(p_xz / 0.006);
	float fine = 1.0 - smoothstep(0.002, 0.008, p_fp);
	r_slope += p_loose * fine * 0.5 * vec2(k.y - 0.5, k.z - 0.5);
	float shade = mix(1.0, mix(1.0, 0.8 + 0.4 * k.y, fine), p_loose) * (1.0 - 0.7 * clamp(shadow, 0.0, 1.0));
	return vec4(white, shade, p_loose, 0.0);
}
// Sand grains (docs/ideas/sand.md, sand glints; the same functions are in scene_raytracing_raygen.glsl). Grains
// of 0.25 mm counted per cell of the pixel's footprint, as the snow's sparkle is (Zirr and Kaplanyan 2016;
// Deliot and Belcour 2023): the cell is the grain size doubled until it covers the footprint.
uint ground_grain_hash(ivec3 p_q, uint p_level) {
	uint h = (uint(p_q.x) * 73856093u) ^ (uint(p_q.y) * 19349663u) ^ (uint(p_q.z) * 83492791u) ^ (p_level * 2654435761u);
	h ^= h >> 16u;
	h *= 0x7feb352du;
	h ^= h >> 15u;
	h *= 0x846ca68bu;
	h ^= h >> 16u;
	return h;
}
// Grain colour: sand is a mix of grains (quartz, feldspar, dark heavy minerals) whose colours average out over
// the footprint, their contrast falling as one over the square root of the grains a cell holds; blended across
// levels so it never steps. An albedo factor about 1.
float ground_grain_layer(vec3 p_pos, float p_footprint, float p_grain, uint p_salt) {
	float lf = max(log2(max(p_footprint, p_grain) / p_grain), 0.0);
	float l0 = floor(lf);
	float v = 0.0;
	for (int k = 0; k < 2; k++) {
		float level = l0 + float(k);
		float cell = p_grain * exp2(level);
		uint h = ground_grain_hash(ivec3(floor(p_pos / cell)), uint(level) + p_salt);
		// The sum of two uniforms: a rounded spread about 0, standard deviation 0.41.
		float s = (float(h & 0xffffu) + float(h >> 16u)) / 65535.0 - 1.0;
		v += (k == 0 ? 1.0 - (lf - l0) : lf - l0) * s / exp2(level);
	}
	return v;
}
// Medium sand (0.25 mm) and the coarse grains, shell bits and dark minerals among it (about 1.2 mm), which are
// what still read as single grains from half a metre.
float ground_grain_speckle(vec3 p_pos, float p_footprint) {
	return 1.0 + 0.8 * ground_grain_layer(p_pos, p_footprint, 0.00025, 0u) + 0.45 * ground_grain_layer(p_pos, p_footprint, 0.0012, 40u);
}
// A share of the grains are clean faces (quartz cleavage, mica flakes) that mirror a light: one facet per cell, as
// snow_glint() with sand's grain and share; returns its normal and weight (0: none).
vec4 ground_glint(vec3 p_pos, vec3 p_n, float p_footprint) {
	const float grain = 0.00025;
	const float share = 0.12;
	float level = floor(max(log2(max(p_footprint, grain) / grain), 0.0));
	if (level > 7.0) {
		return vec4(p_n, 0.0);
	}
	float cell = grain * exp2(level);
	uint h = ground_grain_hash(ivec3(floor(p_pos / cell)), uint(level) + 17u);
	float r0 = float(h & 0x3ffu) / 1023.0;
	float r1 = float((h >> 10u) & 0x3ffu) / 1024.0;
	float r2 = float((h >> 20u) & 0x3ffu) / 1023.0;
	float grains = exp2(2.0 * level);
	float chance = min(share * grains, 1.0);
	if (r0 >= chance) {
		return vec4(p_n, 0.0);
	}
	float tan2 = 0.25 * r1 / max(1.0 - r1, 1e-3);
	float ct = inversesqrt(1.0 + tan2);
	float st = sqrt(max(1.0 - ct * ct, 0.0));
	vec3 t = normalize(cross(p_n, abs(p_n.y) < 0.99 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0)));
	vec3 b = cross(p_n, t);
	float phi = 6.2831853 * r2;
	vec3 f = normalize(p_n * ct + (t * cos(phi) + b * sin(phi)) * st);
	return vec4(f, share / chance / sqrt(max(share * grains, 1.0)));
}
// The share of the skirt the terrain is lowered by at p_xz: none at the field's edge, all past margin + fade.
float ground_deform_lowered(vec2 p_xz) {
	vec2 e = min(p_xz - ground_deform_rect.xy, ground_deform_rect.xy + ground_deform_rect.z - p_xz);
	return smoothstep(ground_deform_skirt.y, ground_deform_skirt.y + ground_deform_skirt.z, min(e.x, e.y));
}
void ground_deform_vertex(mat4 p_model, inout vec3 r_vertex, inout vec3 r_normal, inout vec3 r_tangent, inout vec3 r_binormal) {
	if (ground_deform_rect.z <= 0.0) {
		return;
	}
	vec3 w = (p_model * vec4(r_vertex, 1.0)).xyz;
	mat4 to_model = inverse(p_model);
	if (ground_deform_patch) {
		// The deformed surface, its normal and tangents by central differences over one field texel. Where
		// the terrain is not lowered (the field's outer margin) the patch tucks 5 cm under it.
		float e = max(mix(ground_deform_rect.w, ground_deform_near_rect.w, ground_deform_near_weight(w.xz)), 1e-3);
		// Standing water lifts the patch to its level: the water is the surface there, in both renderers.
		vec2 slope = vec2(ground_deform_top(w.xz + vec2(e, 0.0)) - ground_deform_top(w.xz - vec2(e, 0.0)),
				ground_deform_top(w.xz + vec2(0.0, e)) - ground_deform_top(w.xz - vec2(0.0, e))) / (2.0 * e);
		w.y = ground_deform_top(w.xz) - 0.05 * (1.0 - ground_deform_lowered(w.xz));
		// Ripples, their slope over their own cell.
		if (ground_ripple_rect.z > 0.0) {
			float er = max(ground_ripple_rect.w, 1e-3);
			w.y += ground_ripple(w.xz);
			slope += vec2(ground_ripple(w.xz + vec2(er, 0.0)) - ground_ripple(w.xz - vec2(er, 0.0)),
					ground_ripple(w.xz + vec2(0.0, er)) - ground_ripple(w.xz - vec2(0.0, er))) / (2.0 * er);
		}
		mat3 n_to_model = transpose(mat3(p_model));
		r_normal = normalize(n_to_model * normalize(vec3(-slope.x, 1.0, -slope.y)));
		r_tangent = normalize(n_to_model * normalize(vec3(1.0, slope.x, 0.0)));
		r_binormal = normalize(n_to_model * normalize(vec3(0.0, slope.y, 1.0)));
	} else {
		w.y -= ground_deform_skirt.x * ground_deform_lowered(w.xz);
	}
	r_vertex = (to_model * vec4(w, 1.0)).xyz;
}
// Albedo and roughness factors of turned ground at a world position (1, 1 off the patch).
vec2 ground_deform_tint(vec3 p_world) {
	if (!ground_deform_patch || ground_deform_rect.z <= 0.0) {
		return vec2(1.0);
	}
	vec4 d = ground_deform_sample(p_world.xz);
	// A < 0: muddy water over it, whose surface hides the turned ground's gloss (ground_deform_water_mud()).
	return vec2(d.b, d.a < 0.0 ? 1.0 : d.a);
}
// How far a print, rut, dig, standing water or laid mud has opened the ground's cover (turf, a meadow's tint) to the
// soil under it, 0 to 1: a rut deeper than a few cm, freshly turned or mud-filmed ground, a puddle. A plain step
// presses the sward flat without breaking it.
float ground_deform_exposed(vec3 p_world) {
	if (!ground_deform_patch || ground_deform_rect.z <= 0.0) {
		return 0.0;
	}
	vec4 d = ground_deform_sample(p_world.xz);
	// An old rut the sward has grown back over (mud round 6: A just over 1) shows its ground cover again.
	float regrown = clamp((d.a - 1.0) / 0.02, 0.0, 1.0);
	float relief = smoothstep(0.01, 0.04, abs(d.r)) * (1.0 - regrown);
	float turned = smoothstep(0.03, 0.15, abs(1.0 - d.b));
	float water = d.a < 0.0 ? 1.0 : smoothstep(5e-4, 3e-3, d.g);
	return max(max(relief, turned), water);
}
// Where the deformed ground is mud, 0 to 1 (TerrainMaterial3D's mud_scan slot; docs/ideas/scan-textures.md): ruts,
// digs and prints pressed a centimetre or more and the rims and laid mud they leave, turned and mud-filmed ground, but
// only where the worked soil is wet mud (a dry rut stays crumbly soil): the gloss the patch gives freshly worked wet
// ground (the map's A: mud's 0.35 to 0.7 of the roughness, moist soil's 0.6, dry soil none), or the pore water's
// saturation past half; wallows of muddy water and fresh mud deposits at any wetness. A rut the sward has grown back over
// is ground again. The scan is detail only: the mud's own wetness, water and tint stay the patch's.
float ground_deform_mud_d(vec3 p_world, vec4 d) { // ground_deform_mud() on the field's sample d, already taken
	float regrown = clamp((d.a - 1.0) / 0.02, 0.0, 1.0);
	float worked = max(smoothstep(0.008, 0.03, abs(d.r)), smoothstep(0.03, 0.15, abs(1.0 - d.b))) * (1.0 - regrown);
	float plastic = max(d.a >= 0.0 && d.a <= 1.0 ? 1.0 - smoothstep(0.7, 0.92, d.a) : 0.0, smoothstep(0.35, 0.55, ground_wet_at(p_world, vec3(0.0, 1.0, 0.0)).x));
	float wallow = d.a < 0.0 ? smoothstep(0.0, 0.02, -d.a) : 0.0;
	float laid = clamp(ground_deposit_state(p_world.xz).x, 0.0, 1.0);
	return clamp(max(worked * plastic, max(wallow, laid)), 0.0, 1.0);
}
float ground_deform_mud(vec3 p_world) {
	if (!ground_deform_patch || ground_deform_rect.z <= 0.0) {
		return 0.0;
	}
	return ground_deform_mud_d(p_world, ground_deform_sample(p_world.xz));
}
// A ground scan laid as detail on the plain-material patch (the mud scan, the sand and beach scans): its albedo and
// roughness over their own means (the top mip), so the patch keeps its tint, wetness and water; its normal tilts the
// world normal along the projection's axes p_tu, p_tv. p_w its weight, p_smooth how far a water film or sheen smooths
// it (its colour shows through, its relief and roughness do not). p_params: 1 / tile, normal strength, roughness map
// mean (0 none). The path tracer applies the same lines (scene_raytracing_raygen.glsl rt_ground_scan_detail()).
void ground_scan_detail_axes(sampler2D p_albedo, sampler2D p_normal, sampler2D p_roughness, vec4 p_params, vec2 p_uv, vec3 p_tu, vec3 p_tv, float p_w, float p_smooth, inout vec3 r_albedo, inout float r_roughness, inout vec3 r_normal) {
	if (p_w <= 0.0) {
		return;
	}
	vec3 am = max(textureLod(p_albedo, vec2(0.5), 14.0).rgb, vec3(1e-3));
	r_albedo *= mix(vec3(1.0), texture(p_albedo, p_uv).rgb / am, p_w);
	float ws = p_w * (1.0 - clamp(p_smooth, 0.0, 1.0));
	if (p_params.z > 0.0) { // the roughness map's mean (TerrainMaterialLayer.get_roughness_mean()); 0 none
		r_roughness = clamp(r_roughness * mix(1.0, texture(p_roughness, p_uv).g / p_params.z, ws), 0.02, 1.0);
	}
	vec2 tn = texture(p_normal, p_uv).xy * 2.0 - 1.0;
	r_normal = normalize(r_normal + (p_tu * tn.x + p_tv * tn.y) * p_params.y * ws);
}
// The projections' weights for a world normal: triplanar mapping's (Geiss 2007, GPU Gems 3 ch. 1), |n| to the 4th,
// normalised, so a rut wall or a slip face steeper than about 40 degrees takes the scan from the side instead of
// stretching the top-down map down it into streaks; a projection under 2% is dropped (most ground reads one).
vec3 ground_scan_weights(vec3 p_n) {
	vec3 a = abs(p_n);
	vec3 w = a * a * a * a;
	w /= max(w.x + w.y + w.z, 1e-5);
	w = max(w - 0.02, vec3(0.0));
	return w / max(w.x + w.y + w.z, 1e-5);
}
// A ground scan at a world position on ground of world normal r_normal: triplanar where the ground is steep.
void ground_scan_detail_world(sampler2D p_albedo, sampler2D p_normal, sampler2D p_roughness, vec4 p_params, vec3 p_world, float p_w, float p_smooth, inout vec3 r_albedo, inout float r_roughness, inout vec3 r_normal) {
	if (p_w <= 0.0) {
		return;
	}
	vec3 w = ground_scan_weights(r_normal);
	vec3 q = p_world * p_params.x;
	if (w.y > 0.0) {
		ground_scan_detail_axes(p_albedo, p_normal, p_roughness, p_params, q.xz, vec3(1.0, 0.0, 0.0), vec3(0.0, 0.0, 1.0), p_w * w.y, p_smooth, r_albedo, r_roughness, r_normal);
	}
	if (w.x > 0.0) {
		ground_scan_detail_axes(p_albedo, p_normal, p_roughness, p_params, q.zy, vec3(0.0, 0.0, 1.0), vec3(0.0, 1.0, 0.0), p_w * w.x, p_smooth, r_albedo, r_roughness, r_normal);
	}
	if (w.z > 0.0) {
		ground_scan_detail_axes(p_albedo, p_normal, p_roughness, p_params, q.xy, vec3(1.0, 0.0, 0.0), vec3(0.0, 1.0, 0.0), p_w * w.z, p_smooth, r_albedo, r_roughness, r_normal);
	}
}
// The mud scan on the plain-material patch's mud (docs/ideas/mud.md, close-up detail step 1), the terrain material's
// mud_scan slot on its own patch: where ground_deform_mud() says mud, the scan's grain, smears and pebbles. A height
// blend (the usual layered-terrain one): thin mud fills the scan's low ground first and its high points show last.
// Detail only: its albedo and roughness over their own means (the top mip), so the mud's tint, wetness and water stay
// the patch's; its normal tilts the world normal (triplanar where the ground is steep: ground_scan_detail_world()). The path
// tracer applies the same lines.
void ground_mud_detail(vec3 p_world, float p_mud, float p_smooth, inout vec3 r_albedo, inout float r_roughness, inout vec3 r_normal) {
	if (ground_mud_params.w < 0.5 || p_mud <= 0.0) {
		return;
	}
	vec3 q = p_world * ground_mud_params.x;
	vec3 tw = ground_scan_weights(r_normal);
	float h = tw.y * texture(ground_mud_height, q.xz).r;
	if (tw.y < 1.0) {
		h += tw.x * texture(ground_mud_height, q.zy).r + tw.z * texture(ground_mud_height, q.xy).r;
	}
	float w = clamp((p_mud - 0.6 * (1.0 - h)) / 0.25, 0.0, 1.0);
	ground_scan_detail_world(ground_mud_albedo, ground_mud_normal, ground_mud_roughness, ground_mud_params, p_world, w, p_smooth, r_albedo, r_roughness, r_normal);
}
// Which scan the sand at p_world takes: 1 the beach's, 0 the sand layer's (the terrain's beach mask; the one there is
// where only one is).
float ground_sand_beach(vec3 p_world) {
	float beach = ground_beach_band.w > 0.5 ? 1.0 - smoothstep(ground_beach_band.y, ground_beach_band.y + 4.0, p_world.y - ground_beach_band.x) : 0.0;
	return ground_beach_scan_params.w > 0.5 ? (ground_sand_scan_params.w > 0.5 ? beach : 1.0) : 0.0;
}
// The sand scans on the plain-material patch's sand (docs/ideas/sand.md, "Sand scan in prints"): the terrain's sand
// layer scan, and near the sea its beach overlay scan by the terrain's own beach mask, so a print or a rut on the beach
// carries the grain of the sand round it. Where ground_sand_share() says sand, less the mud's share (mud has its own
// scan). The path tracer applies the same lines.
// p_s: the sand's weight (ground_mud_prepare()'s w: its share less the mud's).
void ground_sand_detail(vec3 p_world, float p_s, float p_smooth, inout vec3 r_albedo, inout float r_roughness, inout vec3 r_normal) {
	if (ground_sand_scan_params.w < 0.5 && ground_beach_scan_params.w < 0.5) {
		return;
	}
	float s = clamp(p_s, 0.0, 1.0);
	if (s <= 0.0) {
		return;
	}
	float beach = ground_sand_beach(p_world);
	if (ground_sand_scan_params.w > 0.5) {
		ground_scan_detail_world(ground_sand_scan_albedo, ground_sand_scan_normal, ground_sand_scan_roughness, ground_sand_scan_params, p_world, s * (1.0 - beach), p_smooth, r_albedo, r_roughness, r_normal);
	}
	if (beach > 0.0) {
		ground_scan_detail_world(ground_beach_scan_albedo, ground_beach_scan_normal, ground_beach_scan_roughness, ground_beach_scan_params, p_world, s * beach, p_smooth, r_albedo, r_roughness, r_normal);
	}
}
// Everything the mud detail reads of the ground at a point, taken once (each step used to take its own: some twenty
// reads of the field a mud pixel). r_d: the field's sample (ground_deform_sample()); r_h4: its relief 8 cm to +x, -x,
// +z and -z (on mud only); r_mud: the mud mask (ground_deform_mud()), the mud scan's relief about its mean, m
// (step 2), and the rim, -1 (hollow) to 1 (crest) (step 3). Off the patch: an untouched sample and no mud.
//
// Step 2, puddles: the scan's relief is its height map over the scan's lumps, some 1.5 cm from hollow to crest, where
// ground_deform_mud() says mud. Water standing on the mud fills the scan's hollows first and its crests break the
// surface (Lagarde 2013's puddles from the height map), so a puddle's edge follows the mud's lumps, not the field's
// cells.
// Step 3, drying: mud does not dry evenly. Its crests and rims, proud of the ground round them and open to the air, dry
// first, and its floors and hollows, where the water drains, stay wet. The rim is the ground's rise over its mean 8 cm
// round (berms, rut lips) plus the scan's lumps, over 1.5 cm. It shifts the mud's own wet look (the field's darkening
// B and gloss A, crests by four fifths, hollows by two fifths: ground_mud_rim_tint()) and the pore water's saturation (ground_mud_wetness()).
//
// Sand gets the same two steps (docs/ideas/sand.md, "Sand puddles and drying"), on the sand the mud leaves
// (ground_sand_share() less the mud's share, r_mud.w). Its relief is the wind ripples' height (ground_ripple()) and the
// sand or beach scan's height map over its mean, some 8 mm from hollow to crest (a sand scan's grain, shell grit and
// small ripple marks): water left by the swash or the rain stands in the ripple troughs and the scan's hollows first,
// and as the sand drains its crests and print lips pale first while the troughs stay dark. Beach sand's surface
// moisture varies most at intermediate wetness, wet and dry patches side by side within decimetres, and little when
// fully wet or dry (Edwards and Namikas 2009, "Small-scale variability in surface moisture on a fine-grained beach";
// ground_mud_wetness()'s 4 s (1 - s)); the drying beach shows its wet/dry boundary as a pattern on the surface (Nield,
// Wiggs and Squirrell 2011, terrestrial laser scanning of a drying beach).
// The path tracer applies the same lines.
void ground_mud_prepare(vec3 p_world, out vec4 r_d, out vec4 r_h4, out vec4 r_mud) {
	r_d = vec4(0.0, 0.0, 1.0, 1.0);
	r_h4 = vec4(0.0);
	r_mud = vec4(0.0);
	if (!ground_deform_patch || ground_deform_rect.z <= 0.0) {
		return;
	}
	vec2 xz = p_world.xz;
	r_d = ground_deform_sample(xz);
	float m = ground_deform_mud_d(p_world, r_d);
	float s = m < 1.0 ? ground_sand_share(xz) * (1.0 - m) : 0.0;
	if (m <= 0.0 && s <= 0.0) {
		return;
	}
	r_h4 = vec4(ground_deform_relief(xz + vec2(0.08, 0.0)), ground_deform_relief(xz - vec2(0.08, 0.0)),
			ground_deform_relief(xz + vec2(0.0, 0.08)), ground_deform_relief(xz - vec2(0.0, 0.08)));
	float rel = 0.0;
	if (m > 0.0 && ground_mud_params.w > 0.5) {
		rel = 0.015 * (texture(ground_mud_height, xz * ground_mud_params.x).r - textureLod(ground_mud_height, vec2(0.5), 14.0).r) * smoothstep(0.0, 0.5, m);
	}
	if (s > 0.0) {
		float sh = ground_ripple(xz);
		float beach = ground_sand_beach(p_world);
		if (ground_sand_scan_params.w > 0.5 && beach < 1.0) {
			sh += 0.008 * (texture(ground_sand_scan_height, xz * ground_sand_scan_params.x).r - textureLod(ground_sand_scan_height, vec2(0.5), 14.0).r) * (1.0 - beach) * smoothstep(0.0, 0.5, s);
		}
		if (beach > 0.0) {
			sh += 0.008 * (texture(ground_beach_scan_height, xz * ground_beach_scan_params.x).r - textureLod(ground_beach_scan_height, vec2(0.5), 14.0).r) * beach * smoothstep(0.0, 0.5, s);
		}
		rel += sh;
	}
	float e = max(r_d.g, 0.0) - r_d.r - 0.25 * dot(r_h4, vec4(1.0)) + rel;
	r_mud = vec4(m, rel, clamp(e / 0.015, -1.0, 1.0), s);
}
// The rim (ground_mud_prepare()'s z) and how much of the ground dries by it: the mud's and the sand's shares.
vec2 ground_mud_rim(vec4 p_mud) {
	return vec2(p_mud.z, max(p_mud.x, p_mud.w));
}
// The field's tint (ground_deform_tint(): darkening, gloss) with the rim's shift: crests a fifth as dark and glossy
// (a crest's skin dries to the air within minutes, the evaporation's falling-rate stage, while the clay under it is
// still wet), hollows 1.4 times (they drain into it).
vec2 ground_mud_rim_tint(vec2 p_tint, vec2 p_rim) {
	float f = 1.0 - p_rim.x * p_rim.y * (p_rim.x > 0.0 ? 0.8 : 0.4);
	return vec2(max(1.0 - (1.0 - p_tint.x) * f, 0.0), p_tint.y <= 1.0 ? max(1.0 - (1.0 - p_tint.y) * f, 0.0) : p_tint.y);
}
// The pore water's saturation p_s with the rim's shift, most in mid drying (4 s (1 - s)), none on fully wet or dry
// ground; and soil darkens most in its first water: its reflectance falls off exponentially with its water content
// (Lobell and Asner 2002, "Moisture effects on soil reflectance"; Lekner and Dorf 1988), so damp soil is most of the
// way to its wet darkness. The look's wetness eases in as (1 - exp(-3 s)) / (1 - exp(-3)), on mud.
float ground_mud_wetness(float p_s, vec2 p_rim) {
	if (p_s <= 0.0 || p_rim.y <= 0.0) {
		return p_s;
	}
	float s1 = clamp(p_s - (p_rim.x > 0.0 ? 0.6 : 0.35) * p_rim.x * 4.0 * p_s * (1.0 - p_s), 0.0, 1.0);
	return mix(p_s, (1.0 - exp(-3.0 * s1)) / (1.0 - exp(-3.0)), p_rim.y);
}
// Tyre smear (mud detail step 4): where a tyre slipped on wet clay it sheared the face smooth (the field's fresh sheen,
// 1 - A, on floors), and the shear leaves the gloss in streaks along the slip, fine grooves a few millimetres apart
// drawn out along the rut (soil smearing under wheel slip; the streaks as stretched noise along a flow direction, as
// Vlachos 2010 stretches ripples along a flow map). The rut's direction is the ground's own: the orientation of the
// relief's gradient over some 16 cm (a structure tensor on a 3 x 3 of the field's heights, its middle cross the rim's, so a rut's two walls
// agree), whose minor axis runs along the rut. Returns the slope (x, z) of the grooves and the roughness factor (mean
// 1); faded past a few millimetres a pixel and where the orientation is unsure. The path tracer applies the same lines.
vec3 ground_tyre_smear(vec2 p_xz, vec4 p_d, vec4 p_h4, float p_ny, float p_fp) {
	float a = p_d.a;
	float sm = (a >= 0.0 && a <= 1.0 ? 1.0 - a : 0.0) * smoothstep(0.5, 0.85, p_ny) * (1.0 - smoothstep(0.01, 0.04, p_fp));
	if (sm <= 0.0) {
		return vec3(0.0, 0.0, 1.0);
	}
	vec2 xz = p_xz;
	// The 3 x 3 (x across, z down): the corners read here, the middle cross is ground_mud_prepare()'s.
	float hh[9];
	hh[0] = ground_deform_relief(xz + vec2(-0.08, -0.08));
	hh[1] = p_h4.w;
	hh[2] = ground_deform_relief(xz + vec2(0.08, -0.08));
	hh[3] = p_h4.y;
	hh[4] = max(p_d.g, 0.0) - p_d.r;
	hh[5] = p_h4.x;
	hh[6] = ground_deform_relief(xz + vec2(-0.08, 0.08));
	hh[7] = p_h4.z;
	hh[8] = ground_deform_relief(xz + vec2(0.08, 0.08));
	float txx = 0.0;
	float txz = 0.0;
	float tzz = 0.0;
	for (int j = 0; j < 2; j++) {
		for (int i = 0; i < 2; i++) {
			float gx = (hh[j * 3 + i + 1] + hh[j * 3 + i + 4] - hh[j * 3 + i] - hh[j * 3 + i + 3]) / 0.16;
			float gz = (hh[j * 3 + i + 3] + hh[j * 3 + i + 4] - hh[j * 3 + i] - hh[j * 3 + i + 1]) / 0.16;
			txx += gx * gx;
			txz += gx * gz;
			tzz += gz * gz;
		}
	}
	float tr = txx + tzz;
	if (tr < 1e-4) {
		return vec3(0.0, 0.0, 1.0);
	}
	float coh = sqrt((txx - tzz) * (txx - tzz) + 4.0 * txz * txz) / tr;
	float th = 0.5 * atan(2.0 * txz, txx - tzz);
	vec2 across = vec2(cos(th), sin(th));
	vec2 along = vec2(-across.y, across.x);
	// Two octaves: millimetre grooves 4 mm apart (and their slope), and the smear's bands 2 cm apart, each faded
	// to its mean once a pixel covers it.
	vec2 q = vec2(dot(xz, across) / 0.004, dot(xz, along) / 0.12);
	vec2 q2 = vec2(dot(xz, across) / 0.02, dot(xz, along) / 0.5);
	float k1 = 1.0 - smoothstep(0.002, 0.008, p_fp);
	float n0 = mix(0.5, ground_ripple_vn(q, 41u), k1);
	float n2 = ground_ripple_vn(q2, 42u);
	float dn = ground_ripple_vn(q + vec2(0.5, 0.0), 41u) - ground_ripple_vn(q - vec2(0.5, 0.0), 41u);
	float w = sm * smoothstep(0.3, 0.7, coh);
	// Grooves 0.8 mm deep over 4 mm: the slope across is d(n) * 0.0008 / 0.004. The sheared face is polished
	// smoother than the clay round it (a mean factor of 0.75), its streaks from 0.3 to 1.2.
	vec2 sl = across * dn * 0.2 * w * k1;
	return vec3(sl, mix(1.0, 0.3 + 0.5 * n0 + 0.4 * n2, w));
}
// Subsoil in deep ruts (mud detail step 6): soil is layered, a dark topsoil (the A horizon, rich in organic matter,
// often 10 to 25 cm, about Munsell 10YR 3/2) over a lighter, warmer subsoil (the B horizon, about 10YR 5/6, its iron
// oxidised). Munsell value 3 to 5 is three times the reflectance (ASTM D1535); wet, both darken, so the factor here is
// about twice in luminance, redder than it is blue. A rut cut past the topsoil shows the subsoil on its walls, banded by depth, and its churned floor a mix
// of the two. On mud (p_mud), from the field's depression (p_dent, its R); the horizon's depth wanders a few centimetres. Returns
// the albedo factor. The path tracer applies the same lines.
vec3 ground_mud_subsoil(vec2 p_xz, float p_dent, float p_ny, float p_mud) {
	if (p_mud <= 0.0) {
		return vec3(1.0);
	}
	float top = 0.12 + 0.06 * (ground_ripple_vn(p_xz / 0.4, 43u) - 0.5);
	float k = smoothstep(top - 0.03, top + 0.03, p_dent) * p_mud * mix(1.0, 0.5, smoothstep(0.85, 0.95, p_ny));
	return mix(vec3(1.0), vec3(2.2, 1.9, 1.15), k);
}
// The clay the standing water carries at a world position, kg/m3 (mud round 3; the map's A under muddy water).
float ground_deform_water_mud(vec3 p_world) {
	if (!ground_deform_patch || ground_deform_rect.z <= 0.0) {
		return 0.0;
	}
	return 400.0 * max(-ground_deform_sample(p_world.xz).a, 0.0);
}
)";
	// The four texels round a point of a map's red and green channels, in textureGather order. The Compatibility renderer
	// (GLSL ES 3.0) has no textureGather: it fetches the same four texels, clamped at the map's edge. Chosen here and not
	// with a shader #if, because BaseMaterial3D hands its code to the server without the shader preprocessor.
	const bool has_texture_gather = !RenderingServer::get_singleton()->is_low_end();
	if (!has_texture_gather) {
		code += R"(
void ground_gather_rg(sampler2D p_map, vec2 p_uv, out vec4 r_r, out vec4 r_g) {
	ivec2 size = textureSize(p_map, 0);
	ivec2 t0 = ivec2(floor(p_uv * vec2(size) - 0.5));
	ivec2 lo = clamp(t0, ivec2(0), size - 1);
	ivec2 hi = clamp(t0 + 1, ivec2(0), size - 1);
	vec4 x = texelFetch(p_map, ivec2(lo.x, hi.y), 0);
	vec4 y = texelFetch(p_map, hi, 0);
	vec4 z = texelFetch(p_map, ivec2(hi.x, lo.y), 0);
	vec4 w = texelFetch(p_map, lo, 0);
	r_r = vec4(x.r, y.r, z.r, w.r);
	r_g = vec4(x.g, y.g, z.g, w.g);
}
)";
	}
	code += R"(
// Standing water's depth between texels. The water's level (bed plus depth) is what varies smoothly, so the depth
// is taken as the level less the bed, interpolated, with dry texels given their wet neighbours' mean level (a
// level-set extension, as heightfield water renderers do at the wet/dry front): the waterline then runs across the
// texels where the level meets the bed. Interpolating the depth itself and thresholding it near zero (the film's
// gloss starts at 20 um) draws every dry texel as a square island with stepped edges. p_r and p_g: the four texels'
// net depression and depth (textureGather order), p_f the position between them.
float ground_water_between(vec4 p_r, vec4 p_g, vec2 p_f) {
	vec4 wet = step(vec4(1e-7), p_g);
	float n = dot(wet, vec4(1.0));
	if (n == 0.0) {
		return 0.0;
	}
	float fill = dot((p_g - p_r) * wet, vec4(1.0)) / n;
	vec4 dz = mix(vec4(fill) + p_r, p_g, wet);
	return max(mix(mix(dz.w, dz.z, p_f.x), mix(dz.x, dz.y, p_f.x), p_f.y), 0.0);
}
// Standing water over the patch at a world position, m (0 off the patch).
float ground_deform_water(vec3 p_world) {
	if (!ground_deform_patch || ground_deform_rect.z <= 0.0) {
		return 0.0;
	}
	vec2 uv = (p_world.xz - ground_deform_rect.xy) / ground_deform_rect.z;
	if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) {
		return 0.0;
	}
	vec2 f = fract(uv * vec2(textureSize(ground_deform_map, 0)) - 0.5);
	vec4 gr, gg;
	GROUND_GATHER_MAP
	float w = ground_water_between(gr, gg, f);
	float nw = ground_deform_near_weight(p_world.xz);
	if (nw > 0.0) {
		vec2 nuv = (p_world.xz - ground_deform_near_rect.xy) / ground_deform_near_rect.z;
		vec2 nf = fract(nuv * vec2(textureSize(ground_deform_near_map, 0)) - 0.5);
		GROUND_GATHER_NEAR
		w = mix(w, ground_water_between(gr, gg, nf), nw);
	}
	return w;
}
)";
	const char *gather = has_texture_gather ? "$r = textureGather($m, $uv, 0); $g = textureGather($m, $uv, 1);" : "ground_gather_rg($m, $uv, $r, $g);";
	const String gather_rg = String(gather).replace("$r", "gr").replace("$g", "gg");
	code = code.replace("GROUND_GATHER_MAP", gather_rg.replace("$m", "ground_deform_map").replace("$uv", "uv"));
	code = code.replace("GROUND_GATHER_NEAR", gather_rg.replace("$m", "ground_deform_near_map").replace("$uv", "nuv"));
	return code;
}

String BaseMaterial3D::get_ground_deform_shader_code() {
	return _ground_deform_code(true, false);
}

void BaseMaterial3D::set_refraction_texture_channel(TextureChannel p_channel) {
	ERR_FAIL_INDEX(p_channel, 5);
	refraction_texture_channel = p_channel;
	_material_set_param(shader_names->refraction_texture_channel, _get_texture_mask(p_channel));
}

BaseMaterial3D::TextureChannel BaseMaterial3D::get_refraction_texture_channel() const {
	return refraction_texture_channel;
}

void BaseMaterial3D::set_z_clip_scale(float p_z_clip_scale) {
	z_clip_scale = p_z_clip_scale;
	_material_set_param(shader_names->z_clip_scale, p_z_clip_scale);
}

float BaseMaterial3D::get_z_clip_scale() const {
	return z_clip_scale;
}

void BaseMaterial3D::set_fov_override(float p_fov_override) {
	fov_override = p_fov_override;
	_material_set_param(shader_names->fov_override, p_fov_override);
}

float BaseMaterial3D::get_fov_override() const {
	return fov_override;
}

Ref<Material> BaseMaterial3D::get_material_for_2d(bool p_shaded, Transparency p_transparency, bool p_double_sided, bool p_billboard, bool p_billboard_y, bool p_msdf, bool p_no_depth, bool p_fixed_size, TextureFilter p_filter, AlphaAntiAliasing p_alpha_antialiasing_mode, bool p_texture_repeat, RID *r_shader_rid) {
	uint64_t key = 0;
	key |= ((int8_t)p_shaded & 0x01) << 0;
	key |= ((int8_t)p_transparency & 0x07) << 1; // Bits 1-3.
	key |= ((int8_t)p_double_sided & 0x01) << 4;
	key |= ((int8_t)p_billboard & 0x01) << 5;
	key |= ((int8_t)p_billboard_y & 0x01) << 6;
	key |= ((int8_t)p_msdf & 0x01) << 7;
	key |= ((int8_t)p_no_depth & 0x01) << 8;
	key |= ((int8_t)p_fixed_size & 0x01) << 9;
	key |= ((int8_t)p_filter & 0x07) << 10; // Bits 10-12.
	key |= ((int8_t)p_alpha_antialiasing_mode & 0x07) << 13; // Bits 13-15.
	key |= ((int8_t)p_texture_repeat & 0x01) << 16;

	if (materials_for_2d.has(key)) {
		if (r_shader_rid) {
			*r_shader_rid = materials_for_2d[key]->get_shader_rid();
		}
		return materials_for_2d[key];
	}

	Ref<StandardMaterial3D> material;
	material.instantiate();

	material->set_shading_mode(p_shaded ? SHADING_MODE_PER_PIXEL : SHADING_MODE_UNSHADED);
	material->set_transparency(p_transparency);
	material->set_cull_mode(p_double_sided ? CULL_DISABLED : CULL_BACK);
	material->set_flag(FLAG_SRGB_VERTEX_COLOR, true);
	material->set_flag(FLAG_ALBEDO_FROM_VERTEX_COLOR, true);
	material->set_flag(FLAG_ALBEDO_TEXTURE_MSDF, p_msdf);
	material->set_flag(FLAG_DISABLE_DEPTH_TEST, p_no_depth);
	material->set_flag(FLAG_FIXED_SIZE, p_fixed_size);
	material->set_flag(FLAG_USE_TEXTURE_REPEAT, p_texture_repeat);
	material->set_alpha_antialiasing(p_alpha_antialiasing_mode);
	material->set_texture_filter(p_filter);
	if (p_billboard || p_billboard_y) {
		material->set_flag(FLAG_BILLBOARD_KEEP_SCALE, true);
		material->set_billboard_mode(p_billboard_y ? BILLBOARD_FIXED_Y : BILLBOARD_ENABLED);
	}

	materials_for_2d[key] = material;

	if (r_shader_rid) {
		*r_shader_rid = materials_for_2d[key]->get_shader_rid();
	}

	return materials_for_2d[key];
}

void BaseMaterial3D::set_on_top_of_alpha() {
	set_transparency(TRANSPARENCY_DISABLED);
	set_render_priority(RENDER_PRIORITY_MAX);
	set_flag(FLAG_DISABLE_DEPTH_TEST, true);
}

void BaseMaterial3D::set_proximity_fade_enabled(bool p_enable) {
	proximity_fade_enabled = p_enable;
	_queue_shader_change();
	notify_property_list_changed();
}

bool BaseMaterial3D::is_proximity_fade_enabled() const {
	return proximity_fade_enabled;
}

void BaseMaterial3D::set_proximity_fade_distance(float p_distance) {
	proximity_fade_distance = MAX(p_distance, 0.01);
	_material_set_param(shader_names->proximity_fade_distance, proximity_fade_distance);
}

float BaseMaterial3D::get_proximity_fade_distance() const {
	return proximity_fade_distance;
}

void BaseMaterial3D::set_msdf_pixel_range(float p_range) {
	msdf_pixel_range = p_range;
	_material_set_param(shader_names->msdf_pixel_range, p_range);
}

float BaseMaterial3D::get_msdf_pixel_range() const {
	return msdf_pixel_range;
}

void BaseMaterial3D::set_msdf_outline_size(float p_size) {
	msdf_outline_size = p_size;
	_material_set_param(shader_names->msdf_outline_size, p_size);
}

float BaseMaterial3D::get_msdf_outline_size() const {
	return msdf_outline_size;
}

void BaseMaterial3D::set_distance_fade(DistanceFadeMode p_mode) {
	distance_fade = p_mode;
	_queue_shader_change();
	notify_property_list_changed();
}

BaseMaterial3D::DistanceFadeMode BaseMaterial3D::get_distance_fade() const {
	return distance_fade;
}

void BaseMaterial3D::set_distance_fade_max_distance(float p_distance) {
	distance_fade_max_distance = p_distance;
	_material_set_param(shader_names->distance_fade_max, distance_fade_max_distance);
}

float BaseMaterial3D::get_distance_fade_max_distance() const {
	return distance_fade_max_distance;
}

void BaseMaterial3D::set_distance_fade_min_distance(float p_distance) {
	distance_fade_min_distance = p_distance;
	_material_set_param(shader_names->distance_fade_min, distance_fade_min_distance);
}

float BaseMaterial3D::get_distance_fade_min_distance() const {
	return distance_fade_min_distance;
}

void BaseMaterial3D::set_emission_operator(EmissionOperator p_op) {
	if (emission_op == p_op) {
		return;
	}
	emission_op = p_op;
	_queue_shader_change();
}

BaseMaterial3D::EmissionOperator BaseMaterial3D::get_emission_operator() const {
	return emission_op;
}

RID BaseMaterial3D::get_rid() const {
	const_cast<BaseMaterial3D *>(this)->_update_shader();
	const_cast<BaseMaterial3D *>(this)->_check_material_rid();
	return _get_material();
}

void BaseMaterial3D::_prepare_stencil_effect() {
	const Ref<Material> current_next_pass = get_next_pass();

	if (stencil_mode == STENCIL_MODE_DISABLED || stencil_mode == STENCIL_MODE_CUSTOM) {
		if (current_next_pass.is_valid() && current_next_pass->has_meta("_stencil_owned")) {
			set_next_pass(current_next_pass->get_next_pass());
		}
		return;
	}

	Ref<BaseMaterial3D> stencil_next_pass;

	if (current_next_pass.is_null() || !current_next_pass->has_meta("_stencil_owned")) {
		stencil_next_pass = Ref<BaseMaterial3D>(memnew(StandardMaterial3D));
		stencil_next_pass->set_meta("_stencil_owned", true);
		stencil_next_pass->set_next_pass(current_next_pass);
		set_next_pass(stencil_next_pass);
	} else {
		stencil_next_pass = current_next_pass;
	}

	switch (stencil_mode) {
		case STENCIL_MODE_DISABLED:
			break;
		case STENCIL_MODE_OUTLINE:
			set_stencil_flags(STENCIL_FLAG_WRITE);
			set_stencil_compare(STENCIL_COMPARE_ALWAYS);
			stencil_next_pass->set_render_priority(get_render_priority() + 1);
			stencil_next_pass->set_shading_mode(SHADING_MODE_UNSHADED);
			stencil_next_pass->set_transparency(TRANSPARENCY_ALPHA);
			stencil_next_pass->set_flag(FLAG_DISABLE_DEPTH_TEST, false);
			stencil_next_pass->set_grow_enabled(true);
			stencil_next_pass->set_grow(stencil_effect_outline_thickness);
			stencil_next_pass->set_albedo(stencil_effect_color);
			stencil_next_pass->set_stencil_mode(STENCIL_MODE_CUSTOM);
			stencil_next_pass->set_stencil_flags(STENCIL_FLAG_READ);
			stencil_next_pass->set_stencil_compare(STENCIL_COMPARE_NOT_EQUAL);
			stencil_next_pass->set_stencil_reference(stencil_reference);
			break;
		case STENCIL_MODE_XRAY:
			set_stencil_flags(STENCIL_FLAG_WRITE);
			set_stencil_compare(STENCIL_COMPARE_ALWAYS);
			stencil_next_pass->set_render_priority(get_render_priority() + 1);
			stencil_next_pass->set_shading_mode(SHADING_MODE_UNSHADED);
			stencil_next_pass->set_transparency(TRANSPARENCY_ALPHA);
			stencil_next_pass->set_flag(FLAG_DISABLE_DEPTH_TEST, true);
			stencil_next_pass->set_grow_enabled(false);
			stencil_next_pass->set_grow(0);
			stencil_next_pass->set_albedo(stencil_effect_color);
			stencil_next_pass->set_stencil_mode(STENCIL_MODE_CUSTOM);
			stencil_next_pass->set_stencil_flags(STENCIL_FLAG_READ);
			stencil_next_pass->set_stencil_compare(STENCIL_COMPARE_NOT_EQUAL);
			stencil_next_pass->set_stencil_reference(stencil_reference);
			break;
		case STENCIL_MODE_CUSTOM:
			break;
		case STENCIL_MODE_MAX:
			break;
	}
}

Ref<BaseMaterial3D> BaseMaterial3D::_get_stencil_next_pass() const {
	const Ref<Material> current_next_pass = get_next_pass();
	Ref<BaseMaterial3D> stencil_next_pass;

	if (current_next_pass.is_valid() && current_next_pass->has_meta("_stencil_owned")) {
		stencil_next_pass = current_next_pass;
	}

	return stencil_next_pass;
}

void BaseMaterial3D::set_stencil_mode(StencilMode p_stencil_mode) {
	if (stencil_mode == p_stencil_mode) {
		return;
	}

	if (p_stencil_mode == StencilMode::STENCIL_MODE_OUTLINE || p_stencil_mode == StencilMode::STENCIL_MODE_XRAY) {
		ERR_FAIL_COND_EDMSG(get_render_priority() >= RENDER_PRIORITY_MAX,
				vformat("Cannot use stencil mode Outline or Xray, when render priority is RENDER_PRIORITY_MAX(%d).", RENDER_PRIORITY_MAX));
	}

	stencil_mode = p_stencil_mode;
	_prepare_stencil_effect();
	_queue_shader_change();
	notify_property_list_changed();
}

BaseMaterial3D::StencilMode BaseMaterial3D::get_stencil_mode() const {
	return stencil_mode;
}

void BaseMaterial3D::set_stencil_flags(int p_stencil_flags) {
	if (stencil_flags == p_stencil_flags) {
		return;
	}

	// If enabling read while already writing, switch to read only.
	if ((p_stencil_flags & STENCIL_FLAG_READ) && (stencil_flags & (STENCIL_FLAG_WRITE | STENCIL_FLAG_WRITE_DEPTH_FAIL))) {
		p_stencil_flags = p_stencil_flags & STENCIL_FLAG_READ;
	}

	// If enabling write while already reading, switch to write or write_depth_fail.
	if ((p_stencil_flags & (STENCIL_FLAG_WRITE | STENCIL_FLAG_WRITE_DEPTH_FAIL)) && (stencil_flags & STENCIL_FLAG_READ)) {
		p_stencil_flags = p_stencil_flags & (STENCIL_FLAG_WRITE | STENCIL_FLAG_WRITE_DEPTH_FAIL);
	}

	// If enabling read+write while already doing neither, only allow read.
	if ((p_stencil_flags & STENCIL_FLAG_READ) && (p_stencil_flags & (STENCIL_FLAG_WRITE | STENCIL_FLAG_WRITE_DEPTH_FAIL))) {
		p_stencil_flags = p_stencil_flags & STENCIL_FLAG_READ;
	}

	stencil_flags = p_stencil_flags;
	_queue_shader_change();
}

int BaseMaterial3D::get_stencil_flags() const {
	return stencil_flags;
}

void BaseMaterial3D::set_stencil_compare(BaseMaterial3D::StencilCompare p_op) {
	if (stencil_compare == p_op) {
		return;
	}

	stencil_compare = p_op;
	_queue_shader_change();
}

BaseMaterial3D::StencilCompare BaseMaterial3D::get_stencil_compare() const {
	return stencil_compare;
}

void BaseMaterial3D::set_stencil_reference(int p_reference) {
	if (stencil_reference == p_reference) {
		return;
	}

	stencil_reference = p_reference;
	_queue_shader_change();

	Ref<BaseMaterial3D> stencil_next_pass = _get_stencil_next_pass();
	if (stencil_next_pass.is_valid()) {
		stencil_next_pass->set_stencil_reference(p_reference);
	}
}

int BaseMaterial3D::get_stencil_reference() const {
	return stencil_reference;
}

void BaseMaterial3D::set_stencil_effect_color(const Color &p_color) {
	if (stencil_effect_color == p_color) {
		return;
	}

	stencil_effect_color = p_color;

	Ref<BaseMaterial3D> stencil_next_pass = _get_stencil_next_pass();
	if (stencil_next_pass.is_valid()) {
		stencil_next_pass->set_albedo(p_color);
	}
}

Color BaseMaterial3D::get_stencil_effect_color() const {
	return stencil_effect_color;
}

void BaseMaterial3D::set_stencil_effect_outline_thickness(float p_outline_thickness) {
	if (stencil_effect_outline_thickness == p_outline_thickness) {
		return;
	}

	stencil_effect_outline_thickness = p_outline_thickness;

	Ref<BaseMaterial3D> stencil_next_pass = _get_stencil_next_pass();
	if (stencil_next_pass.is_valid()) {
		stencil_next_pass->set_grow(p_outline_thickness);
	}
}

float BaseMaterial3D::get_stencil_effect_outline_thickness() const {
	return stencil_effect_outline_thickness;
}

RID BaseMaterial3D::get_shader_rid() const {
	const_cast<BaseMaterial3D *>(this)->_update_shader();
	return shader_rid;
}

Shader::Mode BaseMaterial3D::get_shader_mode() const {
	return Shader::MODE_SPATIAL;
}

void BaseMaterial3D::_bind_methods() {
	ClassDB::bind_static_method("BaseMaterial3D", D_METHOD("get_wetness_shader_code"), &BaseMaterial3D::get_wetness_shader_code);
	ClassDB::bind_static_method("BaseMaterial3D", D_METHOD("get_snow_shader_code"), &BaseMaterial3D::get_snow_shader_code);
	ClassDB::bind_static_method("BaseMaterial3D", D_METHOD("get_surface_rain_shader_code"), &BaseMaterial3D::get_surface_rain_shader_code);
	ClassDB::bind_static_method("BaseMaterial3D", D_METHOD("get_water_light_shader_code"), &BaseMaterial3D::get_water_light_shader_code);
	ClassDB::bind_static_method("BaseMaterial3D", D_METHOD("get_camera_cutout_shader_code"), &BaseMaterial3D::get_camera_cutout_shader_code);
	static_assert(sizeof(MaterialKey) == 16, "MaterialKey should be 16 bytes");

	ClassDB::bind_method(D_METHOD("set_albedo", "albedo"), &BaseMaterial3D::set_albedo);
	ClassDB::bind_method(D_METHOD("get_albedo"), &BaseMaterial3D::get_albedo);

	ClassDB::bind_method(D_METHOD("set_transparency", "transparency"), &BaseMaterial3D::set_transparency);
	ClassDB::bind_method(D_METHOD("get_transparency"), &BaseMaterial3D::get_transparency);

	ClassDB::bind_method(D_METHOD("set_alpha_antialiasing", "alpha_aa"), &BaseMaterial3D::set_alpha_antialiasing);
	ClassDB::bind_method(D_METHOD("get_alpha_antialiasing"), &BaseMaterial3D::get_alpha_antialiasing);

	ClassDB::bind_method(D_METHOD("set_alpha_antialiasing_edge", "edge"), &BaseMaterial3D::set_alpha_antialiasing_edge);
	ClassDB::bind_method(D_METHOD("get_alpha_antialiasing_edge"), &BaseMaterial3D::get_alpha_antialiasing_edge);

	ClassDB::bind_method(D_METHOD("set_shading_mode", "shading_mode"), &BaseMaterial3D::set_shading_mode);
	ClassDB::bind_method(D_METHOD("get_shading_mode"), &BaseMaterial3D::get_shading_mode);

	ClassDB::bind_method(D_METHOD("set_specular", "specular"), &BaseMaterial3D::set_specular);
	ClassDB::bind_method(D_METHOD("get_specular"), &BaseMaterial3D::get_specular);

	ClassDB::bind_method(D_METHOD("set_metallic", "metallic"), &BaseMaterial3D::set_metallic);
	ClassDB::bind_method(D_METHOD("get_metallic"), &BaseMaterial3D::get_metallic);

	ClassDB::bind_method(D_METHOD("set_roughness", "roughness"), &BaseMaterial3D::set_roughness);
	ClassDB::bind_method(D_METHOD("get_roughness"), &BaseMaterial3D::get_roughness);

	ClassDB::bind_method(D_METHOD("set_emission", "emission"), &BaseMaterial3D::set_emission);
	ClassDB::bind_method(D_METHOD("get_emission"), &BaseMaterial3D::get_emission);

	ClassDB::bind_method(D_METHOD("set_emission_energy_multiplier", "emission_energy_multiplier"), &BaseMaterial3D::set_emission_energy_multiplier);
	ClassDB::bind_method(D_METHOD("get_emission_energy_multiplier"), &BaseMaterial3D::get_emission_energy_multiplier);

	ClassDB::bind_method(D_METHOD("set_emission_intensity", "emission_energy_multiplier"), &BaseMaterial3D::set_emission_intensity);
	ClassDB::bind_method(D_METHOD("get_emission_intensity"), &BaseMaterial3D::get_emission_intensity);

	ClassDB::bind_method(D_METHOD("set_emission_indirect_energy", "emission_indirect_energy"), &BaseMaterial3D::set_emission_indirect_energy);
	ClassDB::bind_method(D_METHOD("get_emission_indirect_energy"), &BaseMaterial3D::get_emission_indirect_energy);

	ClassDB::bind_method(D_METHOD("set_normal_scale", "normal_scale"), &BaseMaterial3D::set_normal_scale);
	ClassDB::bind_method(D_METHOD("get_normal_scale"), &BaseMaterial3D::get_normal_scale);

	ClassDB::bind_method(D_METHOD("set_rim", "rim"), &BaseMaterial3D::set_rim);
	ClassDB::bind_method(D_METHOD("get_rim"), &BaseMaterial3D::get_rim);

	ClassDB::bind_method(D_METHOD("set_rim_tint", "rim_tint"), &BaseMaterial3D::set_rim_tint);
	ClassDB::bind_method(D_METHOD("get_rim_tint"), &BaseMaterial3D::get_rim_tint);

	ClassDB::bind_method(D_METHOD("set_clearcoat", "clearcoat"), &BaseMaterial3D::set_clearcoat);
	ClassDB::bind_method(D_METHOD("get_clearcoat"), &BaseMaterial3D::get_clearcoat);

	ClassDB::bind_method(D_METHOD("set_clearcoat_roughness", "clearcoat_roughness"), &BaseMaterial3D::set_clearcoat_roughness);
	ClassDB::bind_method(D_METHOD("get_clearcoat_roughness"), &BaseMaterial3D::get_clearcoat_roughness);

	ClassDB::bind_method(D_METHOD("set_anisotropy", "anisotropy"), &BaseMaterial3D::set_anisotropy);
	ClassDB::bind_method(D_METHOD("get_anisotropy"), &BaseMaterial3D::get_anisotropy);

	ClassDB::bind_method(D_METHOD("set_heightmap_scale", "heightmap_scale"), &BaseMaterial3D::set_heightmap_scale);
	ClassDB::bind_method(D_METHOD("get_heightmap_scale"), &BaseMaterial3D::get_heightmap_scale);

	ClassDB::bind_method(D_METHOD("set_subsurface_scattering_strength", "strength"), &BaseMaterial3D::set_subsurface_scattering_strength);
	ClassDB::bind_method(D_METHOD("get_subsurface_scattering_strength"), &BaseMaterial3D::get_subsurface_scattering_strength);

	ClassDB::bind_method(D_METHOD("set_transmittance_color", "color"), &BaseMaterial3D::set_transmittance_color);
	ClassDB::bind_method(D_METHOD("get_transmittance_color"), &BaseMaterial3D::get_transmittance_color);

	ClassDB::bind_method(D_METHOD("set_transmittance_depth", "depth"), &BaseMaterial3D::set_transmittance_depth);
	ClassDB::bind_method(D_METHOD("get_transmittance_depth"), &BaseMaterial3D::get_transmittance_depth);

	ClassDB::bind_method(D_METHOD("set_transmittance_boost", "boost"), &BaseMaterial3D::set_transmittance_boost);
	ClassDB::bind_method(D_METHOD("get_transmittance_boost"), &BaseMaterial3D::get_transmittance_boost);

	ClassDB::bind_method(D_METHOD("set_backlight", "backlight"), &BaseMaterial3D::set_backlight);
	ClassDB::bind_method(D_METHOD("get_backlight"), &BaseMaterial3D::get_backlight);

	ClassDB::bind_method(D_METHOD("set_refraction", "refraction"), &BaseMaterial3D::set_refraction);
	ClassDB::bind_method(D_METHOD("get_refraction"), &BaseMaterial3D::get_refraction);

	ClassDB::bind_method(D_METHOD("set_transmission", "transmission"), &BaseMaterial3D::set_transmission);
	ClassDB::bind_method(D_METHOD("get_transmission"), &BaseMaterial3D::get_transmission);

	ClassDB::bind_method(D_METHOD("set_transmission_thin_walled", "thin_walled"), &BaseMaterial3D::set_transmission_thin_walled);
	ClassDB::bind_method(D_METHOD("is_transmission_thin_walled"), &BaseMaterial3D::is_transmission_thin_walled);

	ClassDB::bind_method(D_METHOD("set_transmission_ior", "ior"), &BaseMaterial3D::set_transmission_ior);
	ClassDB::bind_method(D_METHOD("get_transmission_ior"), &BaseMaterial3D::get_transmission_ior);

	ClassDB::bind_method(D_METHOD("set_transmission_attenuation_color", "color"), &BaseMaterial3D::set_transmission_attenuation_color);
	ClassDB::bind_method(D_METHOD("get_transmission_attenuation_color"), &BaseMaterial3D::get_transmission_attenuation_color);

	ClassDB::bind_method(D_METHOD("set_transmission_attenuation_distance", "distance"), &BaseMaterial3D::set_transmission_attenuation_distance);
	ClassDB::bind_method(D_METHOD("get_transmission_attenuation_distance"), &BaseMaterial3D::get_transmission_attenuation_distance);
	ClassDB::bind_method(D_METHOD("set_transmission_thickness", "thickness"), &BaseMaterial3D::set_transmission_thickness);
	ClassDB::bind_method(D_METHOD("get_transmission_thickness"), &BaseMaterial3D::get_transmission_thickness);

	ClassDB::bind_method(D_METHOD("set_transmission_scatter_strength", "strength"), &BaseMaterial3D::set_transmission_scatter_strength);
	ClassDB::bind_method(D_METHOD("get_transmission_scatter_strength"), &BaseMaterial3D::get_transmission_scatter_strength);

	ClassDB::bind_method(D_METHOD("set_transmission_scatter_color", "color"), &BaseMaterial3D::set_transmission_scatter_color);
	ClassDB::bind_method(D_METHOD("get_transmission_scatter_color"), &BaseMaterial3D::get_transmission_scatter_color);

	ClassDB::bind_method(D_METHOD("set_transmission_scatter_anisotropy", "anisotropy"), &BaseMaterial3D::set_transmission_scatter_anisotropy);
	ClassDB::bind_method(D_METHOD("get_transmission_scatter_anisotropy"), &BaseMaterial3D::get_transmission_scatter_anisotropy);

	ClassDB::bind_method(D_METHOD("set_hair_color_mode", "mode"), &BaseMaterial3D::set_hair_color_mode);
	ClassDB::bind_method(D_METHOD("get_hair_color_mode"), &BaseMaterial3D::get_hair_color_mode);
	ClassDB::bind_method(D_METHOD("set_hair_melanin", "melanin"), &BaseMaterial3D::set_hair_melanin);
	ClassDB::bind_method(D_METHOD("get_hair_melanin"), &BaseMaterial3D::get_hair_melanin);
	ClassDB::bind_method(D_METHOD("set_hair_melanin_redness", "redness"), &BaseMaterial3D::set_hair_melanin_redness);
	ClassDB::bind_method(D_METHOD("get_hair_melanin_redness"), &BaseMaterial3D::get_hair_melanin_redness);
	ClassDB::bind_method(D_METHOD("set_hair_roughness", "roughness"), &BaseMaterial3D::set_hair_roughness);
	ClassDB::bind_method(D_METHOD("get_hair_roughness"), &BaseMaterial3D::get_hair_roughness);
	ClassDB::bind_method(D_METHOD("set_hair_radial_roughness", "roughness"), &BaseMaterial3D::set_hair_radial_roughness);
	ClassDB::bind_method(D_METHOD("get_hair_radial_roughness"), &BaseMaterial3D::get_hair_radial_roughness);
	ClassDB::bind_method(D_METHOD("set_hair_cuticle_tilt", "degrees"), &BaseMaterial3D::set_hair_cuticle_tilt);
	ClassDB::bind_method(D_METHOD("get_hair_cuticle_tilt"), &BaseMaterial3D::get_hair_cuticle_tilt);
	ClassDB::bind_method(D_METHOD("set_hair_direction", "direction"), &BaseMaterial3D::set_hair_direction);
	ClassDB::bind_method(D_METHOD("get_hair_direction"), &BaseMaterial3D::get_hair_direction);
	ClassDB::bind_method(D_METHOD("set_hair_crown", "crown"), &BaseMaterial3D::set_hair_crown);
	ClassDB::bind_method(D_METHOD("get_hair_crown"), &BaseMaterial3D::get_hair_crown);
	ClassDB::bind_method(D_METHOD("set_hair_cards", "cards"), &BaseMaterial3D::set_hair_cards);
	ClassDB::bind_method(D_METHOD("is_hair_cards"), &BaseMaterial3D::is_hair_cards);
	ClassDB::bind_method(D_METHOD("set_hair_mask_texture_channel", "channel"), &BaseMaterial3D::set_hair_mask_texture_channel);
	ClassDB::bind_method(D_METHOD("get_hair_mask_texture_channel"), &BaseMaterial3D::get_hair_mask_texture_channel);

	ClassDB::bind_method(D_METHOD("set_wetness_porosity", "porosity"), &BaseMaterial3D::set_wetness_porosity);
	ClassDB::bind_method(D_METHOD("get_wetness_porosity"), &BaseMaterial3D::get_wetness_porosity);
	ClassDB::bind_method(D_METHOD("set_wetness_amount", "amount"), &BaseMaterial3D::set_wetness_amount);
	ClassDB::bind_method(D_METHOD("get_wetness_amount"), &BaseMaterial3D::get_wetness_amount);
	ClassDB::bind_method(D_METHOD("set_wetness_from_weather", "enable"), &BaseMaterial3D::set_wetness_from_weather);
	ClassDB::bind_method(D_METHOD("is_wetness_from_weather"), &BaseMaterial3D::is_wetness_from_weather);
	ClassDB::bind_method(D_METHOD("set_wetness_canopy", "enable"), &BaseMaterial3D::set_wetness_canopy);
	ClassDB::bind_method(D_METHOD("is_wetness_canopy"), &BaseMaterial3D::is_wetness_canopy);
	ClassDB::bind_method(D_METHOD("set_water_light", "enable"), &BaseMaterial3D::set_water_light);
	ClassDB::bind_method(D_METHOD("is_water_light"), &BaseMaterial3D::is_water_light);
	ClassDB::bind_method(D_METHOD("set_camera_cutout", "enable"), &BaseMaterial3D::set_camera_cutout);
	ClassDB::bind_method(D_METHOD("is_camera_cutout"), &BaseMaterial3D::is_camera_cutout);
	ClassDB::bind_method(D_METHOD("set_wetness_moving", "enable"), &BaseMaterial3D::set_wetness_moving);
	ClassDB::bind_method(D_METHOD("set_wetness_standing_water", "enable"), &BaseMaterial3D::set_wetness_standing_water);
	ClassDB::bind_method(D_METHOD("is_wetness_standing_water"), &BaseMaterial3D::is_wetness_standing_water);
	ClassDB::bind_method(D_METHOD("set_wetness_standing_relief", "mm"), &BaseMaterial3D::set_wetness_standing_relief);
	ClassDB::bind_method(D_METHOD("get_wetness_standing_relief"), &BaseMaterial3D::get_wetness_standing_relief);
	ClassDB::bind_method(D_METHOD("is_wetness_moving"), &BaseMaterial3D::is_wetness_moving);
	ClassDB::bind_method(D_METHOD("set_wetness_body", "enable"), &BaseMaterial3D::set_wetness_body);
	ClassDB::bind_method(D_METHOD("is_wetness_body"), &BaseMaterial3D::is_wetness_body);
	ClassDB::bind_method(D_METHOD("set_glaze", "enable"), &BaseMaterial3D::set_glaze);
	ClassDB::bind_method(D_METHOD("is_glaze"), &BaseMaterial3D::is_glaze);
	ClassDB::bind_method(D_METHOD("set_snow_amount", "amount"), &BaseMaterial3D::set_snow_amount);
	ClassDB::bind_method(D_METHOD("get_snow_amount"), &BaseMaterial3D::get_snow_amount);
	ClassDB::bind_method(D_METHOD("set_snow_max_slope", "degrees"), &BaseMaterial3D::set_snow_max_slope);
	ClassDB::bind_method(D_METHOD("get_snow_max_slope"), &BaseMaterial3D::get_snow_max_slope);
	ClassDB::bind_method(D_METHOD("set_snow_from_weather", "enable"), &BaseMaterial3D::set_snow_from_weather);
	ClassDB::bind_method(D_METHOD("set_ground_deform_patch", "enable"), &BaseMaterial3D::set_ground_deform_patch);
	ClassDB::bind_method(D_METHOD("is_ground_deform_patch"), &BaseMaterial3D::is_ground_deform_patch);
	ClassDB::bind_method(D_METHOD("set_ground_mud_clod", "enable"), &BaseMaterial3D::set_ground_mud_clod);
	ClassDB::bind_method(D_METHOD("is_ground_mud_clod"), &BaseMaterial3D::is_ground_mud_clod);
	ClassDB::bind_static_method("BaseMaterial3D", D_METHOD("get_ground_deform_shader_code"), &BaseMaterial3D::get_ground_deform_shader_code);
	ClassDB::bind_method(D_METHOD("is_snow_from_weather"), &BaseMaterial3D::is_snow_from_weather);
	ClassDB::bind_method(D_METHOD("set_snow_on_body", "enable"), &BaseMaterial3D::set_snow_on_body);
	ClassDB::bind_method(D_METHOD("is_snow_on_body"), &BaseMaterial3D::is_snow_on_body);

	ClassDB::bind_method(D_METHOD("set_point_size", "point_size"), &BaseMaterial3D::set_point_size);
	ClassDB::bind_method(D_METHOD("get_point_size"), &BaseMaterial3D::get_point_size);

	ClassDB::bind_method(D_METHOD("set_detail_uv", "detail_uv"), &BaseMaterial3D::set_detail_uv);
	ClassDB::bind_method(D_METHOD("get_detail_uv"), &BaseMaterial3D::get_detail_uv);

	ClassDB::bind_method(D_METHOD("set_blend_mode", "blend_mode"), &BaseMaterial3D::set_blend_mode);
	ClassDB::bind_method(D_METHOD("get_blend_mode"), &BaseMaterial3D::get_blend_mode);

	ClassDB::bind_method(D_METHOD("set_depth_draw_mode", "depth_draw_mode"), &BaseMaterial3D::set_depth_draw_mode);
	ClassDB::bind_method(D_METHOD("get_depth_draw_mode"), &BaseMaterial3D::get_depth_draw_mode);

	ClassDB::bind_method(D_METHOD("set_depth_test", "depth_test"), &BaseMaterial3D::set_depth_test);
	ClassDB::bind_method(D_METHOD("get_depth_test"), &BaseMaterial3D::get_depth_test);

	ClassDB::bind_method(D_METHOD("set_cull_mode", "cull_mode"), &BaseMaterial3D::set_cull_mode);
	ClassDB::bind_method(D_METHOD("get_cull_mode"), &BaseMaterial3D::get_cull_mode);

	ClassDB::bind_method(D_METHOD("set_diffuse_mode", "diffuse_mode"), &BaseMaterial3D::set_diffuse_mode);
	ClassDB::bind_method(D_METHOD("get_diffuse_mode"), &BaseMaterial3D::get_diffuse_mode);

	ClassDB::bind_method(D_METHOD("set_specular_mode", "specular_mode"), &BaseMaterial3D::set_specular_mode);
	ClassDB::bind_method(D_METHOD("get_specular_mode"), &BaseMaterial3D::get_specular_mode);

	ClassDB::bind_method(D_METHOD("set_flag", "flag", "enable"), &BaseMaterial3D::set_flag);
	ClassDB::bind_method(D_METHOD("get_flag", "flag"), &BaseMaterial3D::get_flag);

	ClassDB::bind_method(D_METHOD("set_texture_filter", "mode"), &BaseMaterial3D::set_texture_filter);
	ClassDB::bind_method(D_METHOD("get_texture_filter"), &BaseMaterial3D::get_texture_filter);

	ClassDB::bind_method(D_METHOD("set_feature", "feature", "enable"), &BaseMaterial3D::set_feature);
	ClassDB::bind_method(D_METHOD("get_feature", "feature"), &BaseMaterial3D::get_feature);

	ClassDB::bind_method(D_METHOD("set_texture", "param", "texture"), &BaseMaterial3D::set_texture);
	ClassDB::bind_method(D_METHOD("get_texture", "param"), &BaseMaterial3D::get_texture);

	ClassDB::bind_method(D_METHOD("set_detail_blend_mode", "detail_blend_mode"), &BaseMaterial3D::set_detail_blend_mode);
	ClassDB::bind_method(D_METHOD("get_detail_blend_mode"), &BaseMaterial3D::get_detail_blend_mode);

	ClassDB::bind_method(D_METHOD("set_uv1_scale", "scale"), &BaseMaterial3D::set_uv1_scale);
	ClassDB::bind_method(D_METHOD("get_uv1_scale"), &BaseMaterial3D::get_uv1_scale);

	ClassDB::bind_method(D_METHOD("set_uv1_offset", "offset"), &BaseMaterial3D::set_uv1_offset);
	ClassDB::bind_method(D_METHOD("get_uv1_offset"), &BaseMaterial3D::get_uv1_offset);

	ClassDB::bind_method(D_METHOD("set_uv1_triplanar_blend_sharpness", "sharpness"), &BaseMaterial3D::set_uv1_triplanar_blend_sharpness);
	ClassDB::bind_method(D_METHOD("get_uv1_triplanar_blend_sharpness"), &BaseMaterial3D::get_uv1_triplanar_blend_sharpness);

	ClassDB::bind_method(D_METHOD("set_uv2_scale", "scale"), &BaseMaterial3D::set_uv2_scale);
	ClassDB::bind_method(D_METHOD("get_uv2_scale"), &BaseMaterial3D::get_uv2_scale);

	ClassDB::bind_method(D_METHOD("set_uv2_offset", "offset"), &BaseMaterial3D::set_uv2_offset);
	ClassDB::bind_method(D_METHOD("get_uv2_offset"), &BaseMaterial3D::get_uv2_offset);

	ClassDB::bind_method(D_METHOD("set_uv2_triplanar_blend_sharpness", "sharpness"), &BaseMaterial3D::set_uv2_triplanar_blend_sharpness);
	ClassDB::bind_method(D_METHOD("get_uv2_triplanar_blend_sharpness"), &BaseMaterial3D::get_uv2_triplanar_blend_sharpness);

	ClassDB::bind_method(D_METHOD("set_billboard_mode", "mode"), &BaseMaterial3D::set_billboard_mode);
	ClassDB::bind_method(D_METHOD("get_billboard_mode"), &BaseMaterial3D::get_billboard_mode);

	ClassDB::bind_method(D_METHOD("set_particles_anim_h_frames", "frames"), &BaseMaterial3D::set_particles_anim_h_frames);
	ClassDB::bind_method(D_METHOD("get_particles_anim_h_frames"), &BaseMaterial3D::get_particles_anim_h_frames);

	ClassDB::bind_method(D_METHOD("set_particles_anim_v_frames", "frames"), &BaseMaterial3D::set_particles_anim_v_frames);
	ClassDB::bind_method(D_METHOD("get_particles_anim_v_frames"), &BaseMaterial3D::get_particles_anim_v_frames);

	ClassDB::bind_method(D_METHOD("set_particles_anim_loop", "loop"), &BaseMaterial3D::set_particles_anim_loop);
	ClassDB::bind_method(D_METHOD("get_particles_anim_loop"), &BaseMaterial3D::get_particles_anim_loop);

	ClassDB::bind_method(D_METHOD("set_heightmap_deep_parallax", "enable"), &BaseMaterial3D::set_heightmap_deep_parallax);
	ClassDB::bind_method(D_METHOD("is_heightmap_deep_parallax_enabled"), &BaseMaterial3D::is_heightmap_deep_parallax_enabled);

	ClassDB::bind_method(D_METHOD("set_heightmap_deep_parallax_min_layers", "layer"), &BaseMaterial3D::set_heightmap_deep_parallax_min_layers);
	ClassDB::bind_method(D_METHOD("get_heightmap_deep_parallax_min_layers"), &BaseMaterial3D::get_heightmap_deep_parallax_min_layers);

	ClassDB::bind_method(D_METHOD("set_heightmap_deep_parallax_max_layers", "layer"), &BaseMaterial3D::set_heightmap_deep_parallax_max_layers);
	ClassDB::bind_method(D_METHOD("get_heightmap_deep_parallax_max_layers"), &BaseMaterial3D::get_heightmap_deep_parallax_max_layers);

	ClassDB::bind_method(D_METHOD("set_heightmap_deep_parallax_flip_tangent", "flip"), &BaseMaterial3D::set_heightmap_deep_parallax_flip_tangent);
	ClassDB::bind_method(D_METHOD("get_heightmap_deep_parallax_flip_tangent"), &BaseMaterial3D::get_heightmap_deep_parallax_flip_tangent);

	ClassDB::bind_method(D_METHOD("set_heightmap_deep_parallax_flip_binormal", "flip"), &BaseMaterial3D::set_heightmap_deep_parallax_flip_binormal);
	ClassDB::bind_method(D_METHOD("get_heightmap_deep_parallax_flip_binormal"), &BaseMaterial3D::get_heightmap_deep_parallax_flip_binormal);

	ClassDB::bind_method(D_METHOD("set_grow", "amount"), &BaseMaterial3D::set_grow);
	ClassDB::bind_method(D_METHOD("get_grow"), &BaseMaterial3D::get_grow);

	ClassDB::bind_method(D_METHOD("set_emission_operator", "operator"), &BaseMaterial3D::set_emission_operator);
	ClassDB::bind_method(D_METHOD("get_emission_operator"), &BaseMaterial3D::get_emission_operator);

	ClassDB::bind_method(D_METHOD("set_ao_light_affect", "amount"), &BaseMaterial3D::set_ao_light_affect);
	ClassDB::bind_method(D_METHOD("get_ao_light_affect"), &BaseMaterial3D::get_ao_light_affect);

	ClassDB::bind_method(D_METHOD("set_alpha_scissor_threshold", "threshold"), &BaseMaterial3D::set_alpha_scissor_threshold);
	ClassDB::bind_method(D_METHOD("get_alpha_scissor_threshold"), &BaseMaterial3D::get_alpha_scissor_threshold);

	ClassDB::bind_method(D_METHOD("set_alpha_hash_scale", "threshold"), &BaseMaterial3D::set_alpha_hash_scale);
	ClassDB::bind_method(D_METHOD("get_alpha_hash_scale"), &BaseMaterial3D::get_alpha_hash_scale);

	ClassDB::bind_method(D_METHOD("set_grow_enabled", "enable"), &BaseMaterial3D::set_grow_enabled);
	ClassDB::bind_method(D_METHOD("is_grow_enabled"), &BaseMaterial3D::is_grow_enabled);

	ClassDB::bind_method(D_METHOD("set_metallic_texture_channel", "channel"), &BaseMaterial3D::set_metallic_texture_channel);
	ClassDB::bind_method(D_METHOD("get_metallic_texture_channel"), &BaseMaterial3D::get_metallic_texture_channel);

	ClassDB::bind_method(D_METHOD("set_roughness_texture_channel", "channel"), &BaseMaterial3D::set_roughness_texture_channel);
	ClassDB::bind_method(D_METHOD("get_roughness_texture_channel"), &BaseMaterial3D::get_roughness_texture_channel);

	ClassDB::bind_method(D_METHOD("set_ao_texture_channel", "channel"), &BaseMaterial3D::set_ao_texture_channel);
	ClassDB::bind_method(D_METHOD("get_ao_texture_channel"), &BaseMaterial3D::get_ao_texture_channel);

	ClassDB::bind_method(D_METHOD("set_refraction_texture_channel", "channel"), &BaseMaterial3D::set_refraction_texture_channel);
	ClassDB::bind_method(D_METHOD("get_refraction_texture_channel"), &BaseMaterial3D::get_refraction_texture_channel);

	ClassDB::bind_method(D_METHOD("set_proximity_fade_enabled", "enabled"), &BaseMaterial3D::set_proximity_fade_enabled);
	ClassDB::bind_method(D_METHOD("is_proximity_fade_enabled"), &BaseMaterial3D::is_proximity_fade_enabled);

	ClassDB::bind_method(D_METHOD("set_proximity_fade_distance", "distance"), &BaseMaterial3D::set_proximity_fade_distance);
	ClassDB::bind_method(D_METHOD("get_proximity_fade_distance"), &BaseMaterial3D::get_proximity_fade_distance);

	ClassDB::bind_method(D_METHOD("set_msdf_pixel_range", "range"), &BaseMaterial3D::set_msdf_pixel_range);
	ClassDB::bind_method(D_METHOD("get_msdf_pixel_range"), &BaseMaterial3D::get_msdf_pixel_range);

	ClassDB::bind_method(D_METHOD("set_msdf_outline_size", "size"), &BaseMaterial3D::set_msdf_outline_size);
	ClassDB::bind_method(D_METHOD("get_msdf_outline_size"), &BaseMaterial3D::get_msdf_outline_size);

	ClassDB::bind_method(D_METHOD("set_distance_fade", "mode"), &BaseMaterial3D::set_distance_fade);
	ClassDB::bind_method(D_METHOD("get_distance_fade"), &BaseMaterial3D::get_distance_fade);

	ClassDB::bind_method(D_METHOD("set_distance_fade_max_distance", "distance"), &BaseMaterial3D::set_distance_fade_max_distance);
	ClassDB::bind_method(D_METHOD("get_distance_fade_max_distance"), &BaseMaterial3D::get_distance_fade_max_distance);

	ClassDB::bind_method(D_METHOD("set_distance_fade_min_distance", "distance"), &BaseMaterial3D::set_distance_fade_min_distance);
	ClassDB::bind_method(D_METHOD("get_distance_fade_min_distance"), &BaseMaterial3D::get_distance_fade_min_distance);

	ClassDB::bind_method(D_METHOD("set_z_clip_scale", "scale"), &BaseMaterial3D::set_z_clip_scale);
	ClassDB::bind_method(D_METHOD("get_z_clip_scale"), &BaseMaterial3D::get_z_clip_scale);

	ClassDB::bind_method(D_METHOD("set_fov_override", "scale"), &BaseMaterial3D::set_fov_override);
	ClassDB::bind_method(D_METHOD("get_fov_override"), &BaseMaterial3D::get_fov_override);

	ClassDB::bind_method(D_METHOD("set_stencil_mode", "stencil_mode"), &BaseMaterial3D::set_stencil_mode);
	ClassDB::bind_method(D_METHOD("get_stencil_mode"), &BaseMaterial3D::get_stencil_mode);

	ClassDB::bind_method(D_METHOD("set_stencil_flags", "stencil_flags"), &BaseMaterial3D::set_stencil_flags);
	ClassDB::bind_method(D_METHOD("get_stencil_flags"), &BaseMaterial3D::get_stencil_flags);

	ClassDB::bind_method(D_METHOD("set_stencil_compare", "stencil_compare"), &BaseMaterial3D::set_stencil_compare);
	ClassDB::bind_method(D_METHOD("get_stencil_compare"), &BaseMaterial3D::get_stencil_compare);

	ClassDB::bind_method(D_METHOD("set_stencil_reference", "stencil_reference"), &BaseMaterial3D::set_stencil_reference);
	ClassDB::bind_method(D_METHOD("get_stencil_reference"), &BaseMaterial3D::get_stencil_reference);

	ClassDB::bind_method(D_METHOD("set_stencil_effect_color", "stencil_color"), &BaseMaterial3D::set_stencil_effect_color);
	ClassDB::bind_method(D_METHOD("get_stencil_effect_color"), &BaseMaterial3D::get_stencil_effect_color);

	ClassDB::bind_method(D_METHOD("set_stencil_effect_outline_thickness", "stencil_outline_thickness"), &BaseMaterial3D::set_stencil_effect_outline_thickness);
	ClassDB::bind_method(D_METHOD("get_stencil_effect_outline_thickness"), &BaseMaterial3D::get_stencil_effect_outline_thickness);

	ADD_GROUP("Transparency", "");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "transparency", PROPERTY_HINT_ENUM, "Disabled,Alpha,Alpha Scissor,Alpha Hash,Depth Pre-Pass"), "set_transparency", "get_transparency");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "alpha_scissor_threshold", PROPERTY_HINT_RANGE, "0,1,0.001"), "set_alpha_scissor_threshold", "get_alpha_scissor_threshold");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "alpha_hash_scale", PROPERTY_HINT_RANGE, "0,2,0.01"), "set_alpha_hash_scale", "get_alpha_hash_scale");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "alpha_antialiasing_mode", PROPERTY_HINT_ENUM, "Disabled,Alpha Edge Blend,Alpha Edge Clip"), "set_alpha_antialiasing", "get_alpha_antialiasing");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "alpha_antialiasing_edge", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_alpha_antialiasing_edge", "get_alpha_antialiasing_edge");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "blend_mode", PROPERTY_HINT_ENUM, "Mix,Add,Subtract,Multiply,Premultiplied Alpha,Weighted OIT"), "set_blend_mode", "get_blend_mode");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "cull_mode", PROPERTY_HINT_ENUM, "Back,Front,Disabled"), "set_cull_mode", "get_cull_mode");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "depth_draw_mode", PROPERTY_HINT_ENUM, "Opaque Only,Always,Never"), "set_depth_draw_mode", "get_depth_draw_mode");
	ADD_PROPERTYI(PropertyInfo(Variant::BOOL, "no_depth_test"), "set_flag", "get_flag", FLAG_DISABLE_DEPTH_TEST);
	ADD_PROPERTY(PropertyInfo(Variant::INT, "depth_test", PROPERTY_HINT_ENUM, "Default,Inverted"), "set_depth_test", "get_depth_test");
	ADD_PROPERTYI(PropertyInfo(Variant::BOOL, "half_resolution"), "set_flag", "get_flag", FLAG_HALF_RESOLUTION);

	ADD_GROUP("Shading", "");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "shading_mode", PROPERTY_HINT_ENUM, "Unshaded,Per-Pixel,Per-Vertex"), "set_shading_mode", "get_shading_mode");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "diffuse_mode", PROPERTY_HINT_ENUM, "Burley,Lambert,Lambert Wrap,Toon"), "set_diffuse_mode", "get_diffuse_mode");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "specular_mode", PROPERTY_HINT_ENUM, "SchlickGGX,Toon,Disabled"), "set_specular_mode", "get_specular_mode");
	ADD_PROPERTYI(PropertyInfo(Variant::BOOL, "disable_ambient_light"), "set_flag", "get_flag", FLAG_DISABLE_AMBIENT_LIGHT);
	ADD_PROPERTYI(PropertyInfo(Variant::BOOL, "disable_fog"), "set_flag", "get_flag", FLAG_DISABLE_FOG);
	ADD_PROPERTYI(PropertyInfo(Variant::BOOL, "disable_specular_occlusion"), "set_flag", "get_flag", FLAG_DISABLE_SPECULAR_OCCLUSION);

	ADD_GROUP("Vertex Color", "vertex_color");
	ADD_PROPERTYI(PropertyInfo(Variant::BOOL, "vertex_color_use_as_albedo"), "set_flag", "get_flag", FLAG_ALBEDO_FROM_VERTEX_COLOR);
	ADD_PROPERTYI(PropertyInfo(Variant::BOOL, "vertex_color_is_srgb"), "set_flag", "get_flag", FLAG_SRGB_VERTEX_COLOR);

	ADD_GROUP("Albedo", "albedo_");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "albedo_color"), "set_albedo", "get_albedo");
	ADD_PROPERTYI(PropertyInfo(Variant::OBJECT, "albedo_texture", PROPERTY_HINT_RESOURCE_TYPE, Texture2D::get_class_static()), "set_texture", "get_texture", TEXTURE_ALBEDO);
	ADD_PROPERTYI(PropertyInfo(Variant::BOOL, "albedo_texture_force_srgb"), "set_flag", "get_flag", FLAG_ALBEDO_TEXTURE_FORCE_SRGB);
	ADD_PROPERTYI(PropertyInfo(Variant::BOOL, "albedo_texture_msdf"), "set_flag", "get_flag", FLAG_ALBEDO_TEXTURE_MSDF);

	ADD_GROUP("ORM", "orm_");
	ADD_PROPERTYI(PropertyInfo(Variant::OBJECT, "orm_texture", PROPERTY_HINT_RESOURCE_TYPE, Texture2D::get_class_static()), "set_texture", "get_texture", TEXTURE_ORM);

	ADD_GROUP("Metallic", "metallic_");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "metallic", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_metallic", "get_metallic");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "metallic_specular", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_specular", "get_specular");
	ADD_PROPERTYI(PropertyInfo(Variant::OBJECT, "metallic_texture", PROPERTY_HINT_RESOURCE_TYPE, Texture2D::get_class_static()), "set_texture", "get_texture", TEXTURE_METALLIC);
	ADD_PROPERTY(PropertyInfo(Variant::INT, "metallic_texture_channel", PROPERTY_HINT_ENUM, "Red,Green,Blue,Alpha,Gray"), "set_metallic_texture_channel", "get_metallic_texture_channel");

	ADD_GROUP("Roughness", "roughness_");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "roughness", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_roughness", "get_roughness");
	ADD_PROPERTYI(PropertyInfo(Variant::OBJECT, "roughness_texture", PROPERTY_HINT_RESOURCE_TYPE, Texture2D::get_class_static()), "set_texture", "get_texture", TEXTURE_ROUGHNESS);
	ADD_PROPERTY(PropertyInfo(Variant::INT, "roughness_texture_channel", PROPERTY_HINT_ENUM, "Red,Green,Blue,Alpha,Gray"), "set_roughness_texture_channel", "get_roughness_texture_channel");

	ADD_GROUP("Emission", "emission_");
	ADD_PROPERTYI(PropertyInfo(Variant::BOOL, "emission_enabled", PROPERTY_HINT_GROUP_ENABLE), "set_feature", "get_feature", FEATURE_EMISSION);
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "emission", PROPERTY_HINT_COLOR_NO_ALPHA), "set_emission", "get_emission");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "emission_energy_multiplier", PROPERTY_HINT_RANGE, "0,16,0.01,or_greater"), "set_emission_energy_multiplier", "get_emission_energy_multiplier");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "emission_intensity", PROPERTY_HINT_RANGE, "0,100000.0,0.01,or_greater,suffix:nt"), "set_emission_intensity", "get_emission_intensity");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "emission_indirect_energy", PROPERTY_HINT_RANGE, "0,16,0.01,or_greater"), "set_emission_indirect_energy", "get_emission_indirect_energy");

	ADD_PROPERTY(PropertyInfo(Variant::INT, "emission_operator", PROPERTY_HINT_ENUM, "Add,Multiply"), "set_emission_operator", "get_emission_operator");
	ADD_PROPERTYI(PropertyInfo(Variant::BOOL, "emission_on_uv2"), "set_flag", "get_flag", FLAG_EMISSION_ON_UV2);
	ADD_PROPERTYI(PropertyInfo(Variant::OBJECT, "emission_texture", PROPERTY_HINT_RESOURCE_TYPE, Texture2D::get_class_static()), "set_texture", "get_texture", TEXTURE_EMISSION);

	ADD_GROUP("Normal Map", "normal_");
	ADD_PROPERTYI(PropertyInfo(Variant::BOOL, "normal_enabled", PROPERTY_HINT_GROUP_ENABLE), "set_feature", "get_feature", FEATURE_NORMAL_MAPPING);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "normal_scale", PROPERTY_HINT_RANGE, "-16,16,0.01"), "set_normal_scale", "get_normal_scale");
	ADD_PROPERTYI(PropertyInfo(Variant::OBJECT, "normal_texture", PROPERTY_HINT_RESOURCE_TYPE, Texture2D::get_class_static()), "set_texture", "get_texture", TEXTURE_NORMAL);

	ADD_GROUP("Bent Normal Map", "bent_normal_");
	ADD_PROPERTYI(PropertyInfo(Variant::BOOL, "bent_normal_enabled", PROPERTY_HINT_GROUP_ENABLE), "set_feature", "get_feature", FEATURE_BENT_NORMAL_MAPPING);
	ADD_PROPERTYI(PropertyInfo(Variant::OBJECT, "bent_normal_texture", PROPERTY_HINT_RESOURCE_TYPE, Texture2D::get_class_static()), "set_texture", "get_texture", TEXTURE_BENT_NORMAL);

	ADD_GROUP("Rim", "rim_");
	ADD_PROPERTYI(PropertyInfo(Variant::BOOL, "rim_enabled", PROPERTY_HINT_GROUP_ENABLE), "set_feature", "get_feature", FEATURE_RIM);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "rim", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_rim", "get_rim");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "rim_tint", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_rim_tint", "get_rim_tint");
	ADD_PROPERTYI(PropertyInfo(Variant::OBJECT, "rim_texture", PROPERTY_HINT_RESOURCE_TYPE, Texture2D::get_class_static()), "set_texture", "get_texture", TEXTURE_RIM);

	ADD_GROUP("Clearcoat", "clearcoat_");
	ADD_PROPERTYI(PropertyInfo(Variant::BOOL, "clearcoat_enabled", PROPERTY_HINT_GROUP_ENABLE), "set_feature", "get_feature", FEATURE_CLEARCOAT);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "clearcoat", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_clearcoat", "get_clearcoat");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "clearcoat_roughness", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_clearcoat_roughness", "get_clearcoat_roughness");
	ADD_PROPERTYI(PropertyInfo(Variant::OBJECT, "clearcoat_texture", PROPERTY_HINT_RESOURCE_TYPE, Texture2D::get_class_static()), "set_texture", "get_texture", TEXTURE_CLEARCOAT);

	ADD_GROUP("Anisotropy", "anisotropy_");
	ADD_PROPERTYI(PropertyInfo(Variant::BOOL, "anisotropy_enabled", PROPERTY_HINT_GROUP_ENABLE), "set_feature", "get_feature", FEATURE_ANISOTROPY);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "anisotropy", PROPERTY_HINT_RANGE, "-1,1,0.01"), "set_anisotropy", "get_anisotropy");
	ADD_PROPERTYI(PropertyInfo(Variant::OBJECT, "anisotropy_flowmap", PROPERTY_HINT_RESOURCE_TYPE, Texture2D::get_class_static()), "set_texture", "get_texture", TEXTURE_FLOWMAP);

	ADD_GROUP("Ambient Occlusion", "ao_");
	ADD_PROPERTYI(PropertyInfo(Variant::BOOL, "ao_enabled", PROPERTY_HINT_GROUP_ENABLE), "set_feature", "get_feature", FEATURE_AMBIENT_OCCLUSION);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "ao_light_affect", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_ao_light_affect", "get_ao_light_affect");
	ADD_PROPERTYI(PropertyInfo(Variant::OBJECT, "ao_texture", PROPERTY_HINT_RESOURCE_TYPE, Texture2D::get_class_static()), "set_texture", "get_texture", TEXTURE_AMBIENT_OCCLUSION);
	ADD_PROPERTYI(PropertyInfo(Variant::BOOL, "ao_on_uv2"), "set_flag", "get_flag", FLAG_AO_ON_UV2);
	ADD_PROPERTY(PropertyInfo(Variant::INT, "ao_texture_channel", PROPERTY_HINT_ENUM, "Red,Green,Blue,Alpha,Gray"), "set_ao_texture_channel", "get_ao_texture_channel");

	ADD_GROUP("Height", "heightmap_");
	ADD_PROPERTYI(PropertyInfo(Variant::BOOL, "heightmap_enabled", PROPERTY_HINT_GROUP_ENABLE), "set_feature", "get_feature", FEATURE_HEIGHT_MAPPING);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "heightmap_scale", PROPERTY_HINT_RANGE, "-16,16,0.001"), "set_heightmap_scale", "get_heightmap_scale");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "heightmap_deep_parallax"), "set_heightmap_deep_parallax", "is_heightmap_deep_parallax_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "heightmap_min_layers", PROPERTY_HINT_RANGE, "1,64,1"), "set_heightmap_deep_parallax_min_layers", "get_heightmap_deep_parallax_min_layers");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "heightmap_max_layers", PROPERTY_HINT_RANGE, "1,64,1"), "set_heightmap_deep_parallax_max_layers", "get_heightmap_deep_parallax_max_layers");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "heightmap_flip_tangent"), "set_heightmap_deep_parallax_flip_tangent", "get_heightmap_deep_parallax_flip_tangent");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "heightmap_flip_binormal"), "set_heightmap_deep_parallax_flip_binormal", "get_heightmap_deep_parallax_flip_binormal");
	ADD_PROPERTYI(PropertyInfo(Variant::OBJECT, "heightmap_texture", PROPERTY_HINT_RESOURCE_TYPE, Texture2D::get_class_static()), "set_texture", "get_texture", TEXTURE_HEIGHTMAP);
	ADD_PROPERTYI(PropertyInfo(Variant::BOOL, "heightmap_flip_texture"), "set_flag", "get_flag", FLAG_INVERT_HEIGHTMAP);

	ADD_GROUP("Subsurf Scatter", "subsurf_scatter_");
	ADD_PROPERTYI(PropertyInfo(Variant::BOOL, "subsurf_scatter_enabled", PROPERTY_HINT_GROUP_ENABLE), "set_feature", "get_feature", FEATURE_SUBSURFACE_SCATTERING);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "subsurf_scatter_strength", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_subsurface_scattering_strength", "get_subsurface_scattering_strength");
	ADD_PROPERTYI(PropertyInfo(Variant::BOOL, "subsurf_scatter_skin_mode"), "set_flag", "get_flag", FLAG_SUBSURFACE_MODE_SKIN);
	ADD_PROPERTYI(PropertyInfo(Variant::OBJECT, "subsurf_scatter_texture", PROPERTY_HINT_RESOURCE_TYPE, Texture2D::get_class_static()), "set_texture", "get_texture", TEXTURE_SUBSURFACE_SCATTERING);

	ADD_SUBGROUP("Transmittance", "subsurf_scatter_transmittance_");
	ADD_PROPERTYI(PropertyInfo(Variant::BOOL, "subsurf_scatter_transmittance_enabled", PROPERTY_HINT_GROUP_ENABLE), "set_feature", "get_feature", FEATURE_SUBSURFACE_TRANSMITTANCE);
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "subsurf_scatter_transmittance_color"), "set_transmittance_color", "get_transmittance_color");
	ADD_PROPERTYI(PropertyInfo(Variant::OBJECT, "subsurf_scatter_transmittance_texture", PROPERTY_HINT_RESOURCE_TYPE, Texture2D::get_class_static()), "set_texture", "get_texture", TEXTURE_SUBSURFACE_TRANSMITTANCE);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "subsurf_scatter_transmittance_depth", PROPERTY_HINT_RANGE, "0.001,8,0.001,or_greater"), "set_transmittance_depth", "get_transmittance_depth");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "subsurf_scatter_transmittance_boost", PROPERTY_HINT_RANGE, "0.00,1.0,0.01"), "set_transmittance_boost", "get_transmittance_boost");

	ADD_GROUP("Back Lighting", "backlight_");
	ADD_PROPERTYI(PropertyInfo(Variant::BOOL, "backlight_enabled", PROPERTY_HINT_GROUP_ENABLE), "set_feature", "get_feature", FEATURE_BACKLIGHT);
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "backlight", PROPERTY_HINT_COLOR_NO_ALPHA), "set_backlight", "get_backlight");
	ADD_PROPERTYI(PropertyInfo(Variant::OBJECT, "backlight_texture", PROPERTY_HINT_RESOURCE_TYPE, Texture2D::get_class_static()), "set_texture", "get_texture", TEXTURE_BACKLIGHT);

	ADD_GROUP("Refraction", "refraction_");
	ADD_PROPERTYI(PropertyInfo(Variant::BOOL, "refraction_enabled", PROPERTY_HINT_GROUP_ENABLE), "set_feature", "get_feature", FEATURE_REFRACTION);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "refraction_scale", PROPERTY_HINT_RANGE, "-1,1,0.01"), "set_refraction", "get_refraction");
	ADD_PROPERTYI(PropertyInfo(Variant::OBJECT, "refraction_texture", PROPERTY_HINT_RESOURCE_TYPE, Texture2D::get_class_static()), "set_texture", "get_texture", TEXTURE_REFRACTION);
	ADD_PROPERTY(PropertyInfo(Variant::INT, "refraction_texture_channel", PROPERTY_HINT_ENUM, "Red,Green,Blue,Alpha,Gray"), "set_refraction_texture_channel", "get_refraction_texture_channel");

	ADD_GROUP("Transmission", "transmission_");
	ADD_PROPERTYI(PropertyInfo(Variant::BOOL, "transmission_enabled", PROPERTY_HINT_GROUP_ENABLE), "set_feature", "get_feature", FEATURE_TRANSMISSION);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "transmission_amount", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_transmission", "get_transmission");
	ADD_PROPERTYI(PropertyInfo(Variant::OBJECT, "transmission_texture", PROPERTY_HINT_RESOURCE_TYPE, Texture2D::get_class_static()), "set_texture", "get_texture", TEXTURE_TRANSMISSION);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "transmission_thin_walled"), "set_transmission_thin_walled", "is_transmission_thin_walled");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "transmission_ior", PROPERTY_HINT_RANGE, "1,3,0.01"), "set_transmission_ior", "get_transmission_ior");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "transmission_attenuation_color", PROPERTY_HINT_COLOR_NO_ALPHA), "set_transmission_attenuation_color", "get_transmission_attenuation_color");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "transmission_attenuation_distance", PROPERTY_HINT_RANGE, "0,1000,0.01,or_greater,suffix:m"), "set_transmission_attenuation_distance", "get_transmission_attenuation_distance");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "transmission_thickness", PROPERTY_HINT_RANGE, "0,10,0.001,or_greater,suffix:m"), "set_transmission_thickness", "get_transmission_thickness");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "transmission_scatter_strength", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_transmission_scatter_strength", "get_transmission_scatter_strength");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "transmission_scatter_color", PROPERTY_HINT_COLOR_NO_ALPHA), "set_transmission_scatter_color", "get_transmission_scatter_color");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "transmission_scatter_anisotropy", PROPERTY_HINT_RANGE, "-0.99,0.99,0.01"), "set_transmission_scatter_anisotropy", "get_transmission_scatter_anisotropy");

	ADD_GROUP("Hair", "hair_");
	ADD_PROPERTYI(PropertyInfo(Variant::BOOL, "hair_enabled", PROPERTY_HINT_GROUP_ENABLE), "set_feature", "get_feature", FEATURE_HAIR);
	ADD_PROPERTY(PropertyInfo(Variant::INT, "hair_color_mode", PROPERTY_HINT_ENUM, "Albedo,Melanin"), "set_hair_color_mode", "get_hair_color_mode");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "hair_melanin", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_hair_melanin", "get_hair_melanin");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "hair_melanin_redness", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_hair_melanin_redness", "get_hair_melanin_redness");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "hair_roughness", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_hair_roughness", "get_hair_roughness");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "hair_radial_roughness", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_hair_radial_roughness", "get_hair_radial_roughness");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "hair_cuticle_tilt", PROPERTY_HINT_RANGE, "-10,10,0.1,degrees"), "set_hair_cuticle_tilt", "get_hair_cuticle_tilt");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "hair_direction", PROPERTY_HINT_ENUM, "Crown,Tangent,Bitangent,Strands"), "set_hair_direction", "get_hair_direction");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "hair_crown", PROPERTY_HINT_NONE, "suffix:m"), "set_hair_crown", "get_hair_crown");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "hair_cards"), "set_hair_cards", "is_hair_cards");
	ADD_PROPERTYI(PropertyInfo(Variant::OBJECT, "hair_mask_texture", PROPERTY_HINT_RESOURCE_TYPE, Texture2D::get_class_static()), "set_texture", "get_texture", TEXTURE_HAIR_MASK);
	ADD_PROPERTY(PropertyInfo(Variant::INT, "hair_mask_texture_channel", PROPERTY_HINT_ENUM, "Red,Green,Blue,Alpha,Gray"), "set_hair_mask_texture_channel", "get_hair_mask_texture_channel");

	ADD_GROUP("Wetness", "wetness_");
	ADD_PROPERTYI(PropertyInfo(Variant::BOOL, "wetness_enabled", PROPERTY_HINT_GROUP_ENABLE), "set_feature", "get_feature", FEATURE_WETNESS);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "wetness_porosity", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_wetness_porosity", "get_wetness_porosity");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "wetness_amount", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_wetness_amount", "get_wetness_amount");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "wetness_from_weather"), "set_wetness_from_weather", "is_wetness_from_weather");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "wetness_canopy"), "set_wetness_canopy", "is_wetness_canopy");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "wetness_moving"), "set_wetness_moving", "is_wetness_moving");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "wetness_body"), "set_wetness_body", "is_wetness_body");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "wetness_standing_water"), "set_wetness_standing_water", "is_wetness_standing_water");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "wetness_standing_relief", PROPERTY_HINT_RANGE, "0,50,0.1,suffix:mm"), "set_wetness_standing_relief", "get_wetness_standing_relief");

	ADD_GROUP("Water Light", "");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "water_light"), "set_water_light", "is_water_light");

	ADD_GROUP("Glaze", "");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "glaze"), "set_glaze", "is_glaze");

	ADD_GROUP("Snow", "snow_");
	ADD_PROPERTYI(PropertyInfo(Variant::BOOL, "snow_enabled", PROPERTY_HINT_GROUP_ENABLE), "set_feature", "get_feature", FEATURE_SNOW);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "snow_amount", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_snow_amount", "get_snow_amount");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "snow_max_slope", PROPERTY_HINT_RANGE, "0,90,0.1,degrees"), "set_snow_max_slope", "get_snow_max_slope");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "snow_from_weather"), "set_snow_from_weather", "is_snow_from_weather");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "snow_on_body"), "set_snow_on_body", "is_snow_on_body");

	ADD_GROUP("Ground Deform", "ground_deform_");
	ADD_PROPERTYI(PropertyInfo(Variant::BOOL, "ground_deform_enabled", PROPERTY_HINT_GROUP_ENABLE), "set_feature", "get_feature", FEATURE_GROUND_DEFORM);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "ground_deform_patch"), "set_ground_deform_patch", "is_ground_deform_patch");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "ground_mud_clod"), "set_ground_mud_clod", "is_ground_mud_clod");

	ADD_GROUP("Mud", "mud_");
	ADD_PROPERTYI(PropertyInfo(Variant::BOOL, "mud_enabled", PROPERTY_HINT_GROUP_ENABLE), "set_feature", "get_feature", FEATURE_MUD);

	ADD_GROUP("Detail", "detail_");
	ADD_PROPERTYI(PropertyInfo(Variant::BOOL, "detail_enabled", PROPERTY_HINT_GROUP_ENABLE), "set_feature", "get_feature", FEATURE_DETAIL);
	ADD_PROPERTYI(PropertyInfo(Variant::OBJECT, "detail_mask", PROPERTY_HINT_RESOURCE_TYPE, Texture2D::get_class_static()), "set_texture", "get_texture", TEXTURE_DETAIL_MASK);
	ADD_PROPERTY(PropertyInfo(Variant::INT, "detail_blend_mode", PROPERTY_HINT_ENUM, "Mix,Add,Subtract,Multiply"), "set_detail_blend_mode", "get_detail_blend_mode");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "detail_uv_layer", PROPERTY_HINT_ENUM, "UV1,UV2"), "set_detail_uv", "get_detail_uv");
	ADD_PROPERTYI(PropertyInfo(Variant::OBJECT, "detail_albedo", PROPERTY_HINT_RESOURCE_TYPE, Texture2D::get_class_static()), "set_texture", "get_texture", TEXTURE_DETAIL_ALBEDO);
	ADD_PROPERTYI(PropertyInfo(Variant::OBJECT, "detail_normal", PROPERTY_HINT_RESOURCE_TYPE, Texture2D::get_class_static()), "set_texture", "get_texture", TEXTURE_DETAIL_NORMAL);

	ADD_GROUP("UV1", "uv1_");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "uv1_scale", PROPERTY_HINT_LINK), "set_uv1_scale", "get_uv1_scale");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "uv1_offset"), "set_uv1_offset", "get_uv1_offset");
	ADD_PROPERTYI(PropertyInfo(Variant::BOOL, "uv1_triplanar"), "set_flag", "get_flag", FLAG_UV1_USE_TRIPLANAR);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "uv1_triplanar_sharpness", PROPERTY_HINT_EXP_EASING), "set_uv1_triplanar_blend_sharpness", "get_uv1_triplanar_blend_sharpness");
	ADD_PROPERTYI(PropertyInfo(Variant::BOOL, "uv1_world_triplanar"), "set_flag", "get_flag", FLAG_UV1_USE_WORLD_TRIPLANAR);

	ADD_GROUP("UV2", "uv2_");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "uv2_scale", PROPERTY_HINT_LINK), "set_uv2_scale", "get_uv2_scale");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "uv2_offset"), "set_uv2_offset", "get_uv2_offset");
	ADD_PROPERTYI(PropertyInfo(Variant::BOOL, "uv2_triplanar"), "set_flag", "get_flag", FLAG_UV2_USE_TRIPLANAR);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "uv2_triplanar_sharpness", PROPERTY_HINT_EXP_EASING), "set_uv2_triplanar_blend_sharpness", "get_uv2_triplanar_blend_sharpness");
	ADD_PROPERTYI(PropertyInfo(Variant::BOOL, "uv2_world_triplanar"), "set_flag", "get_flag", FLAG_UV2_USE_WORLD_TRIPLANAR);

	ADD_GROUP("Sampling", "texture_");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "texture_filter", PROPERTY_HINT_ENUM, "Nearest,Linear,Nearest Mipmap,Linear Mipmap,Nearest Mipmap Anisotropic,Linear Mipmap Anisotropic"), "set_texture_filter", "get_texture_filter");
	ADD_PROPERTYI(PropertyInfo(Variant::BOOL, "texture_repeat"), "set_flag", "get_flag", FLAG_USE_TEXTURE_REPEAT);

	ADD_GROUP("Shadows", "");
	ADD_PROPERTYI(PropertyInfo(Variant::BOOL, "disable_receive_shadows"), "set_flag", "get_flag", FLAG_DONT_RECEIVE_SHADOWS);
	ADD_PROPERTYI(PropertyInfo(Variant::BOOL, "shadow_to_opacity"), "set_flag", "get_flag", FLAG_USE_SHADOW_TO_OPACITY);

	ADD_GROUP("Billboard", "billboard_");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "billboard_mode", PROPERTY_HINT_ENUM, "Disabled,Enabled,Y-Billboard,Particle Billboard"), "set_billboard_mode", "get_billboard_mode");
	ADD_PROPERTYI(PropertyInfo(Variant::BOOL, "billboard_keep_scale"), "set_flag", "get_flag", FLAG_BILLBOARD_KEEP_SCALE);

	ADD_GROUP("Particles Anim", "particles_anim_");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "particles_anim_h_frames", PROPERTY_HINT_RANGE, "1,128,1"), "set_particles_anim_h_frames", "get_particles_anim_h_frames");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "particles_anim_v_frames", PROPERTY_HINT_RANGE, "1,128,1"), "set_particles_anim_v_frames", "get_particles_anim_v_frames");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "particles_anim_loop"), "set_particles_anim_loop", "get_particles_anim_loop");

	ADD_GROUP("Grow", "grow_");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "grow", PROPERTY_HINT_GROUP_ENABLE), "set_grow_enabled", "is_grow_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "grow_amount", PROPERTY_HINT_RANGE, "-16,16,0.001,suffix:m"), "set_grow", "get_grow");

	ADD_GROUP("Transform", "");
	ADD_PROPERTYI(PropertyInfo(Variant::BOOL, "fixed_size"), "set_flag", "get_flag", FLAG_FIXED_SIZE);
	ADD_PROPERTYI(PropertyInfo(Variant::BOOL, "use_point_size"), "set_flag", "get_flag", FLAG_USE_POINT_SIZE);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "point_size", PROPERTY_HINT_RANGE, "0.1,128,0.1,suffix:px"), "set_point_size", "get_point_size");
	ADD_PROPERTYI(PropertyInfo(Variant::BOOL, "use_particle_trails"), "set_flag", "get_flag", FLAG_PARTICLE_TRAILS_MODE);
	ADD_PROPERTYI(PropertyInfo(Variant::BOOL, "use_z_clip_scale"), "set_flag", "get_flag", FLAG_USE_Z_CLIP_SCALE);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "z_clip_scale", PROPERTY_HINT_RANGE, "0.01,1.0,0.01"), "set_z_clip_scale", "get_z_clip_scale");
	ADD_PROPERTYI(PropertyInfo(Variant::BOOL, "use_fov_override"), "set_flag", "get_flag", FLAG_USE_FOV_OVERRIDE);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "fov_override", PROPERTY_HINT_RANGE, "1,179,0.1,degrees"), "set_fov_override", "get_fov_override");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "camera_cutout"), "set_camera_cutout", "is_camera_cutout");

	ADD_GROUP("Proximity Fade", "proximity_fade_");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "proximity_fade_enabled", PROPERTY_HINT_GROUP_ENABLE), "set_proximity_fade_enabled", "is_proximity_fade_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "proximity_fade_distance", PROPERTY_HINT_RANGE, "0.01,4096,0.01,suffix:m"), "set_proximity_fade_distance", "get_proximity_fade_distance");

	ADD_GROUP("MSDF", "msdf_");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "msdf_pixel_range", PROPERTY_HINT_RANGE, "1,100,1"), "set_msdf_pixel_range", "get_msdf_pixel_range");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "msdf_outline_size", PROPERTY_HINT_RANGE, "0,250,1"), "set_msdf_outline_size", "get_msdf_outline_size");

	ADD_GROUP("Distance Fade", "distance_fade_");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "distance_fade_mode", PROPERTY_HINT_ENUM, "Disabled,PixelAlpha,PixelDither,ObjectDither"), "set_distance_fade", "get_distance_fade");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "distance_fade_min_distance", PROPERTY_HINT_RANGE, "0,4096,0.01,suffix:m"), "set_distance_fade_min_distance", "get_distance_fade_min_distance");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "distance_fade_max_distance", PROPERTY_HINT_RANGE, "0,4096,0.01,suffix:m"), "set_distance_fade_max_distance", "get_distance_fade_max_distance");

	ADD_GROUP("Stencil", "stencil_");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "stencil_mode", PROPERTY_HINT_ENUM, "Disabled,Outline,X-Ray,Custom"), "set_stencil_mode", "get_stencil_mode");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "stencil_flags", PROPERTY_HINT_FLAGS, "Read,Write,Write Depth Fail"), "set_stencil_flags", "get_stencil_flags");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "stencil_compare", PROPERTY_HINT_ENUM, "Always,Less,Equal,Less Or Equal,Greater,Not Equal,Greater Or Equal"), "set_stencil_compare", "get_stencil_compare");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "stencil_reference", PROPERTY_HINT_RANGE, "0,255,1"), "set_stencil_reference", "get_stencil_reference");

	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "stencil_color", PROPERTY_HINT_NONE), "set_stencil_effect_color", "get_stencil_effect_color");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "stencil_outline_thickness", PROPERTY_HINT_RANGE, "0,1,0.001,or_greater,suffix:m"), "set_stencil_effect_outline_thickness", "get_stencil_effect_outline_thickness");

	BIND_ENUM_CONSTANT(TEXTURE_ALBEDO);
	BIND_ENUM_CONSTANT(TEXTURE_METALLIC);
	BIND_ENUM_CONSTANT(TEXTURE_ROUGHNESS);
	BIND_ENUM_CONSTANT(TEXTURE_EMISSION);
	BIND_ENUM_CONSTANT(TEXTURE_NORMAL);
	BIND_ENUM_CONSTANT(TEXTURE_BENT_NORMAL);
	BIND_ENUM_CONSTANT(TEXTURE_TRANSMISSION);
	BIND_ENUM_CONSTANT(TEXTURE_HAIR_MASK);
	BIND_ENUM_CONSTANT(TEXTURE_RIM);
	BIND_ENUM_CONSTANT(TEXTURE_CLEARCOAT);
	BIND_ENUM_CONSTANT(TEXTURE_FLOWMAP);
	BIND_ENUM_CONSTANT(TEXTURE_AMBIENT_OCCLUSION);
	BIND_ENUM_CONSTANT(TEXTURE_HEIGHTMAP);
	BIND_ENUM_CONSTANT(TEXTURE_SUBSURFACE_SCATTERING);
	BIND_ENUM_CONSTANT(TEXTURE_SUBSURFACE_TRANSMITTANCE);
	BIND_ENUM_CONSTANT(TEXTURE_BACKLIGHT);
	BIND_ENUM_CONSTANT(TEXTURE_REFRACTION);
	BIND_ENUM_CONSTANT(TEXTURE_DETAIL_MASK);
	BIND_ENUM_CONSTANT(TEXTURE_DETAIL_ALBEDO);
	BIND_ENUM_CONSTANT(TEXTURE_DETAIL_NORMAL);
	BIND_ENUM_CONSTANT(TEXTURE_ORM);
	BIND_ENUM_CONSTANT(TEXTURE_MAX);

	BIND_ENUM_CONSTANT(TEXTURE_FILTER_NEAREST);
	BIND_ENUM_CONSTANT(TEXTURE_FILTER_LINEAR);
	BIND_ENUM_CONSTANT(TEXTURE_FILTER_NEAREST_WITH_MIPMAPS);
	BIND_ENUM_CONSTANT(TEXTURE_FILTER_LINEAR_WITH_MIPMAPS);
	BIND_ENUM_CONSTANT(TEXTURE_FILTER_NEAREST_WITH_MIPMAPS_ANISOTROPIC);
	BIND_ENUM_CONSTANT(TEXTURE_FILTER_LINEAR_WITH_MIPMAPS_ANISOTROPIC);
	BIND_ENUM_CONSTANT(TEXTURE_FILTER_MAX);

	BIND_ENUM_CONSTANT(DETAIL_UV_1);
	BIND_ENUM_CONSTANT(DETAIL_UV_2);

	BIND_ENUM_CONSTANT(TRANSPARENCY_DISABLED);
	BIND_ENUM_CONSTANT(TRANSPARENCY_ALPHA);
	BIND_ENUM_CONSTANT(TRANSPARENCY_ALPHA_SCISSOR);
	BIND_ENUM_CONSTANT(TRANSPARENCY_ALPHA_HASH);
	BIND_ENUM_CONSTANT(TRANSPARENCY_ALPHA_DEPTH_PRE_PASS);
	BIND_ENUM_CONSTANT(TRANSPARENCY_MAX);

	BIND_ENUM_CONSTANT(SHADING_MODE_UNSHADED);
	BIND_ENUM_CONSTANT(SHADING_MODE_PER_PIXEL);
	BIND_ENUM_CONSTANT(SHADING_MODE_PER_VERTEX);
	BIND_ENUM_CONSTANT(SHADING_MODE_MAX);

	BIND_ENUM_CONSTANT(FEATURE_EMISSION);
	BIND_ENUM_CONSTANT(FEATURE_NORMAL_MAPPING);
	BIND_ENUM_CONSTANT(FEATURE_RIM);
	BIND_ENUM_CONSTANT(FEATURE_CLEARCOAT);
	BIND_ENUM_CONSTANT(FEATURE_ANISOTROPY);
	BIND_ENUM_CONSTANT(FEATURE_AMBIENT_OCCLUSION);
	BIND_ENUM_CONSTANT(FEATURE_HEIGHT_MAPPING);
	BIND_ENUM_CONSTANT(FEATURE_SUBSURFACE_SCATTERING);
	BIND_ENUM_CONSTANT(FEATURE_SUBSURFACE_TRANSMITTANCE);
	BIND_ENUM_CONSTANT(FEATURE_BACKLIGHT);
	BIND_ENUM_CONSTANT(FEATURE_REFRACTION);
	BIND_ENUM_CONSTANT(FEATURE_DETAIL);
	BIND_ENUM_CONSTANT(FEATURE_BENT_NORMAL_MAPPING);
	BIND_ENUM_CONSTANT(FEATURE_TRANSMISSION);
	BIND_ENUM_CONSTANT(FEATURE_HAIR);
	BIND_ENUM_CONSTANT(FEATURE_WETNESS);
	BIND_ENUM_CONSTANT(FEATURE_SNOW);
	BIND_ENUM_CONSTANT(FEATURE_GROUND_DEFORM);
	BIND_ENUM_CONSTANT(FEATURE_MUD);
	BIND_ENUM_CONSTANT(FEATURE_MAX);

	BIND_ENUM_CONSTANT(BLEND_MODE_MIX);
	BIND_ENUM_CONSTANT(BLEND_MODE_ADD);
	BIND_ENUM_CONSTANT(BLEND_MODE_SUB);
	BIND_ENUM_CONSTANT(BLEND_MODE_MUL);
	BIND_ENUM_CONSTANT(BLEND_MODE_PREMULT_ALPHA);
	BIND_ENUM_CONSTANT(BLEND_MODE_OIT);

	BIND_ENUM_CONSTANT(ALPHA_ANTIALIASING_OFF);
	BIND_ENUM_CONSTANT(ALPHA_ANTIALIASING_ALPHA_TO_COVERAGE);
	BIND_ENUM_CONSTANT(ALPHA_ANTIALIASING_ALPHA_TO_COVERAGE_AND_TO_ONE);

	BIND_ENUM_CONSTANT(DEPTH_DRAW_OPAQUE_ONLY);
	BIND_ENUM_CONSTANT(DEPTH_DRAW_ALWAYS);
	BIND_ENUM_CONSTANT(DEPTH_DRAW_DISABLED);

	BIND_ENUM_CONSTANT(DEPTH_TEST_DEFAULT);
	BIND_ENUM_CONSTANT(DEPTH_TEST_INVERTED);

	BIND_ENUM_CONSTANT(CULL_BACK);
	BIND_ENUM_CONSTANT(CULL_FRONT);
	BIND_ENUM_CONSTANT(CULL_DISABLED);

	BIND_ENUM_CONSTANT(FLAG_DISABLE_DEPTH_TEST);
	BIND_ENUM_CONSTANT(FLAG_ALBEDO_FROM_VERTEX_COLOR);
	BIND_ENUM_CONSTANT(FLAG_SRGB_VERTEX_COLOR);
	BIND_ENUM_CONSTANT(FLAG_USE_POINT_SIZE);
	BIND_ENUM_CONSTANT(FLAG_FIXED_SIZE);
	BIND_ENUM_CONSTANT(FLAG_BILLBOARD_KEEP_SCALE);
	BIND_ENUM_CONSTANT(FLAG_UV1_USE_TRIPLANAR);
	BIND_ENUM_CONSTANT(FLAG_UV2_USE_TRIPLANAR);
	BIND_ENUM_CONSTANT(FLAG_UV1_USE_WORLD_TRIPLANAR);
	BIND_ENUM_CONSTANT(FLAG_UV2_USE_WORLD_TRIPLANAR);
	BIND_ENUM_CONSTANT(FLAG_AO_ON_UV2);
	BIND_ENUM_CONSTANT(FLAG_EMISSION_ON_UV2);
	BIND_ENUM_CONSTANT(FLAG_ALBEDO_TEXTURE_FORCE_SRGB);
	BIND_ENUM_CONSTANT(FLAG_DONT_RECEIVE_SHADOWS);
	BIND_ENUM_CONSTANT(FLAG_DISABLE_AMBIENT_LIGHT);
	BIND_ENUM_CONSTANT(FLAG_USE_SHADOW_TO_OPACITY);
	BIND_ENUM_CONSTANT(FLAG_USE_TEXTURE_REPEAT);
	BIND_ENUM_CONSTANT(FLAG_INVERT_HEIGHTMAP);
	BIND_ENUM_CONSTANT(FLAG_SUBSURFACE_MODE_SKIN);
	BIND_ENUM_CONSTANT(FLAG_PARTICLE_TRAILS_MODE);
	BIND_ENUM_CONSTANT(FLAG_ALBEDO_TEXTURE_MSDF);
	BIND_ENUM_CONSTANT(FLAG_DISABLE_FOG);
	BIND_ENUM_CONSTANT(FLAG_DISABLE_SPECULAR_OCCLUSION);
	BIND_ENUM_CONSTANT(FLAG_USE_Z_CLIP_SCALE);
	BIND_ENUM_CONSTANT(FLAG_USE_FOV_OVERRIDE);
	BIND_ENUM_CONSTANT(FLAG_HALF_RESOLUTION);
	BIND_ENUM_CONSTANT(FLAG_MAX);

	BIND_ENUM_CONSTANT(DIFFUSE_BURLEY);
	BIND_ENUM_CONSTANT(DIFFUSE_LAMBERT);
	BIND_ENUM_CONSTANT(DIFFUSE_LAMBERT_WRAP);
	BIND_ENUM_CONSTANT(DIFFUSE_TOON);

	BIND_ENUM_CONSTANT(SPECULAR_SCHLICK_GGX);
	BIND_ENUM_CONSTANT(SPECULAR_TOON);
	BIND_ENUM_CONSTANT(SPECULAR_DISABLED);

	BIND_ENUM_CONSTANT(BILLBOARD_DISABLED);
	BIND_ENUM_CONSTANT(BILLBOARD_ENABLED);
	BIND_ENUM_CONSTANT(BILLBOARD_FIXED_Y);
	BIND_ENUM_CONSTANT(BILLBOARD_PARTICLES);

	BIND_ENUM_CONSTANT(TEXTURE_CHANNEL_RED);
	BIND_ENUM_CONSTANT(TEXTURE_CHANNEL_GREEN);
	BIND_ENUM_CONSTANT(TEXTURE_CHANNEL_BLUE);
	BIND_ENUM_CONSTANT(TEXTURE_CHANNEL_ALPHA);
	BIND_ENUM_CONSTANT(TEXTURE_CHANNEL_GRAYSCALE);

	BIND_ENUM_CONSTANT(HAIR_COLOR_ALBEDO);
	BIND_ENUM_CONSTANT(HAIR_COLOR_MELANIN);
	BIND_ENUM_CONSTANT(HAIR_COLOR_MAX);

	BIND_ENUM_CONSTANT(HAIR_DIRECTION_CROWN);
	BIND_ENUM_CONSTANT(HAIR_DIRECTION_TANGENT);
	BIND_ENUM_CONSTANT(HAIR_DIRECTION_BITANGENT);
	BIND_ENUM_CONSTANT(HAIR_DIRECTION_STRANDS);
	BIND_ENUM_CONSTANT(HAIR_DIRECTION_MAX);

	BIND_ENUM_CONSTANT(EMISSION_OP_ADD);
	BIND_ENUM_CONSTANT(EMISSION_OP_MULTIPLY);

	BIND_ENUM_CONSTANT(DISTANCE_FADE_DISABLED);
	BIND_ENUM_CONSTANT(DISTANCE_FADE_PIXEL_ALPHA);
	BIND_ENUM_CONSTANT(DISTANCE_FADE_PIXEL_DITHER);
	BIND_ENUM_CONSTANT(DISTANCE_FADE_OBJECT_DITHER);

	BIND_ENUM_CONSTANT(STENCIL_MODE_DISABLED);
	BIND_ENUM_CONSTANT(STENCIL_MODE_OUTLINE);
	BIND_ENUM_CONSTANT(STENCIL_MODE_XRAY);
	BIND_ENUM_CONSTANT(STENCIL_MODE_CUSTOM);

	BIND_ENUM_CONSTANT(STENCIL_FLAG_READ);
	BIND_ENUM_CONSTANT(STENCIL_FLAG_WRITE);
	BIND_ENUM_CONSTANT(STENCIL_FLAG_WRITE_DEPTH_FAIL);

	BIND_ENUM_CONSTANT(STENCIL_COMPARE_ALWAYS);
	BIND_ENUM_CONSTANT(STENCIL_COMPARE_LESS);
	BIND_ENUM_CONSTANT(STENCIL_COMPARE_EQUAL);
	BIND_ENUM_CONSTANT(STENCIL_COMPARE_LESS_OR_EQUAL);
	BIND_ENUM_CONSTANT(STENCIL_COMPARE_GREATER);
	BIND_ENUM_CONSTANT(STENCIL_COMPARE_NOT_EQUAL);
	BIND_ENUM_CONSTANT(STENCIL_COMPARE_GREATER_OR_EQUAL);
}

BaseMaterial3D::BaseMaterial3D(bool p_orm) :
		element(this) {
	orm = p_orm;
	// Initialize to the same values as the shader
	set_albedo(Color(1.0, 1.0, 1.0, 1.0));
	set_specular(0.5);
	set_roughness(1.0);
	set_metallic(0.0);
	set_emission(Color(0, 0, 0));
	set_emission_energy_multiplier(1.0);
	set_emission_indirect_energy(1.0);
	set_normal_scale(1);
	set_rim(1.0);
	set_rim_tint(0.5);
	set_clearcoat(1);
	set_clearcoat_roughness(0.5);
	set_anisotropy(0);
	set_heightmap_scale(5.0);
	set_subsurface_scattering_strength(0);
	set_backlight(Color(0, 0, 0));
	set_transmittance_color(Color(1, 1, 1, 1));
	set_transmittance_depth(0.1);
	set_transmittance_boost(0.0);
	set_refraction(0.05);
	set_transmission(1.0);
	set_transmission_ior(1.5);
	set_transmission_attenuation_color(Color(1, 1, 1));
	set_transmission_attenuation_distance(0.0);
	set_transmission_thickness(0.0);
	set_transmission_scatter_strength(0.0);
	set_transmission_scatter_color(Color(1, 1, 1));
	set_transmission_scatter_anisotropy(0.0);
	set_hair_melanin(0.5);
	set_hair_melanin_redness(0.0);
	set_hair_roughness(0.3);
	set_hair_radial_roughness(0.3);
	set_hair_cuticle_tilt(2.0);
	set_hair_crown(Vector3(0, 1.7, 0));
	set_hair_mask_texture_channel(TEXTURE_CHANNEL_RED);
	set_wetness_porosity(0.5);
	set_wetness_amount(1.0);
	set_wetness_standing_relief(8.0);
	set_snow_amount(1.0);
	set_snow_max_slope(60.0);
	set_point_size(1);
	set_uv1_offset(Vector3(0, 0, 0));
	set_uv1_scale(Vector3(1, 1, 1));
	set_uv1_triplanar_blend_sharpness(1);
	set_uv2_offset(Vector3(0, 0, 0));
	set_uv2_scale(Vector3(1, 1, 1));
	set_uv2_triplanar_blend_sharpness(1);
	set_billboard_mode(BILLBOARD_DISABLED);
	set_particles_anim_h_frames(1);
	set_particles_anim_v_frames(1);
	set_particles_anim_loop(false);

	set_transparency(TRANSPARENCY_DISABLED);
	set_alpha_antialiasing(ALPHA_ANTIALIASING_OFF);
	// Alpha scissor threshold of 0.5 matches the glTF specification and Label3D default.
	// <https://www.khronos.org/registry/glTF/specs/2.0/glTF-2.0.html#_material_alphacutoff>
	set_alpha_scissor_threshold(0.5);
	set_alpha_hash_scale(1.0);
	set_alpha_antialiasing_edge(0.3);

	set_proximity_fade_distance(1);
	set_distance_fade_min_distance(0);
	set_distance_fade_max_distance(10);

	set_ao_light_affect(0.0);

	set_metallic_texture_channel(TEXTURE_CHANNEL_RED);
	set_roughness_texture_channel(TEXTURE_CHANNEL_RED);
	set_ao_texture_channel(TEXTURE_CHANNEL_RED);
	set_refraction_texture_channel(TEXTURE_CHANNEL_RED);

	set_grow(0.0);

	set_msdf_pixel_range(4.0);
	set_msdf_outline_size(0.0);

	set_heightmap_deep_parallax_min_layers(8);
	set_heightmap_deep_parallax_max_layers(32);
	set_heightmap_deep_parallax_flip_tangent(false); //also sets binormal

	set_z_clip_scale(1.0);
	set_fov_override(75.0);

	set_stencil_mode(STENCIL_MODE_DISABLED);

	flags[FLAG_ALBEDO_TEXTURE_MSDF] = false;
	flags[FLAG_USE_TEXTURE_REPEAT] = true;

	current_key.invalid_key = 1;
}

BaseMaterial3D::~BaseMaterial3D() {
	ERR_FAIL_NULL(RS::get_singleton());

	{
		MutexLock lock(shader_map_mutex);
		if (shader_map.has(current_key)) {
			shader_map[current_key].users--;
			if (shader_map[current_key].users == 0) {
				// Deallocate shader which is no longer in use.
				RS::get_singleton()->free_rid(shader_map[current_key].shader);
				shader_map.erase(current_key);
			}
		}
	}

	if (_get_material().is_valid()) {
		RS::get_singleton()->material_set_shader(_get_material(), RID());
	}
}

//////////////////////

#ifndef DISABLE_DEPRECATED
// Kept for compatibility from 3.x to 4.0.
bool StandardMaterial3D::_set(const StringName &p_name, const Variant &p_value) {
	if (p_name == "flags_transparent") {
		bool transparent = p_value;
		if (transparent) {
			set_transparency(TRANSPARENCY_ALPHA);
		}
		return true;
	} else if (p_name == "flags_unshaded") {
		bool unshaded = p_value;
		if (unshaded) {
			set_shading_mode(SHADING_MODE_UNSHADED);
		}
		return true;
	} else if (p_name == "flags_vertex_lighting") {
		bool vertex_lit = p_value;
		if (vertex_lit && get_shading_mode() != SHADING_MODE_UNSHADED) {
			set_shading_mode(SHADING_MODE_PER_VERTEX);
		}
		return true;
	} else if (p_name == "params_use_alpha_scissor") {
		bool use_scissor = p_value;
		if (use_scissor) {
			set_transparency(TRANSPARENCY_ALPHA_SCISSOR);
		}
		return true;
	} else if (p_name == "params_use_alpha_hash") {
		bool use_hash = p_value;
		if (use_hash) {
			set_transparency(TRANSPARENCY_ALPHA_HASH);
		}
		return true;
	} else if (p_name == "params_depth_draw_mode") {
		int mode = p_value;
		if (mode == 3) {
			set_transparency(TRANSPARENCY_ALPHA_DEPTH_PRE_PASS);
		}
		return true;
	} else if (p_name == "depth_enabled") {
		bool enabled = p_value;
		if (enabled) {
			set_feature(FEATURE_HEIGHT_MAPPING, true);
			set_flag(FLAG_INVERT_HEIGHTMAP, true);
		}
		return true;
	} else {
		static const Pair<const char *, const char *> remaps[] = {
			{ "flags_use_shadow_to_opacity", "shadow_to_opacity" },
			{ "flags_use_shadow_to_opacity", "shadow_to_opacity" },
			{ "flags_no_depth_test", "no_depth_test" },
			{ "flags_use_point_size", "use_point_size" },
			{ "flags_fixed_size", "fixed_size" },
			{ "flags_albedo_tex_force_srgb", "albedo_texture_force_srgb" },
			{ "flags_do_not_receive_shadows", "disable_receive_shadows" },
			{ "flags_disable_ambient_light", "disable_ambient_light" },
			{ "params_diffuse_mode", "diffuse_mode" },
			{ "params_specular_mode", "specular_mode" },
			{ "params_blend_mode", "blend_mode" },
			{ "params_cull_mode", "cull_mode" },
			{ "params_depth_draw_mode", "params_depth_draw_mode" },
			{ "params_point_size", "point_size" },
			{ "params_billboard_mode", "billboard_mode" },
			{ "params_billboard_keep_scale", "billboard_keep_scale" },
			{ "params_grow", "grow" },
			{ "params_grow_amount", "grow_amount" },
			{ "params_alpha_scissor_threshold", "alpha_scissor_threshold" },
			{ "params_alpha_hash_scale", "alpha_hash_scale" },
			{ "params_alpha_antialiasing_edge", "alpha_antialiasing_edge" },

			{ "depth_scale", "heightmap_scale" },
			{ "depth_deep_parallax", "heightmap_deep_parallax" },
			{ "depth_min_layers", "heightmap_min_layers" },
			{ "depth_max_layers", "heightmap_max_layers" },
			{ "depth_flip_tangent", "heightmap_flip_tangent" },
			{ "depth_flip_binormal", "heightmap_flip_binormal" },
			{ "depth_texture", "heightmap_texture" },

			{ "emission_energy", "emission_energy_multiplier" },

			{ nullptr, nullptr },
		};

		int idx = 0;
		while (remaps[idx].first) {
			if (p_name == remaps[idx].first) {
				set(remaps[idx].second, p_value);
				return true;
			}
			idx++;
		}

		WARN_PRINT("Godot 3.x SpatialMaterial remapped parameter not found: " + String(p_name));
		return true;
	}
}

#endif // DISABLE_DEPRECATED

///////////////////////
