/**************************************************************************/
/*  water_settled_shader.cpp                                              */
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

#include "water_settled_shader.h"

#include "core/string/string_builder.h"

#include <cmath>

namespace {

// A float as the shader language reads it: always with a point, and exact.
bool write_float(float p_value, String &r_text) {
	if (!Math::is_finite(p_value)) {
		return false;
	}
	String t = String::num_scientific(p_value);
	const int e = t.find_char('e');
	const String digits = e < 0 ? t : t.substr(0, e);
	if (!digits.contains_char('.')) {
		t = digits + ".0" + (e < 0 ? String() : t.substr(e));
	}
	r_text += t;
	return true;
}

// A number that someone typed, or a switch: exact in four digits. One computed or measured has more, and its last ones
// differ between runs, maths libraries and GPUs.
bool is_plain(float p_value) {
	if (p_value == 0.0f || !Math::is_finite(p_value)) {
		return true;
	}
	const double unit = Math::pow(10.0, Math::floor(std::log10(Math::abs(double(p_value)))) - 3.0);
	return float(Math::round(double(p_value) / unit) * unit) == p_value;
}

bool is_plain(const Variant &p_value) {
	switch (p_value.get_type()) {
		case Variant::FLOAT:
			return is_plain(float(p_value));
		case Variant::VECTOR2: {
			const Vector2 a = p_value;
			return is_plain(a.x) && is_plain(a.y);
		}
		case Variant::VECTOR3: {
			const Vector3 a = p_value;
			return is_plain(a.x) && is_plain(a.y) && is_plain(a.z);
		}
		case Variant::VECTOR4: {
			const Vector4 a = p_value;
			return is_plain(a.x) && is_plain(a.y) && is_plain(a.z) && is_plain(a.w);
		}
		default:
			return true;
	}
}

// A value as a constant of the shader's type; empty = not one this knows how to write.
String write_value(const String &p_type, const Variant &p_value) {
	const Variant::Type vt = p_value.get_type();
	if (p_type == "bool" || p_type == "int" || p_type == "float") {
		if (vt != Variant::BOOL && vt != Variant::INT && vt != Variant::FLOAT) {
			return String();
		}
		if (p_type == "bool") {
			return bool(p_value) ? "true" : "false";
		}
		if (p_type == "int") {
			return itos(int64_t(p_value));
		}
		String t;
		return write_float(float(p_value), t) ? t : String();
	}
	float v[4];
	int n = 0;
	switch (vt) {
		case Variant::VECTOR2: {
			const Vector2 a = p_value;
			v[n++] = a.x;
			v[n++] = a.y;
		} break;
		case Variant::VECTOR3: {
			const Vector3 a = p_value;
			v[n++] = a.x;
			v[n++] = a.y;
			v[n++] = a.z;
		} break;
		case Variant::VECTOR4: {
			const Vector4 a = p_value;
			v[n++] = a.x;
			v[n++] = a.y;
			v[n++] = a.z;
			v[n++] = a.w;
		} break;
		default:
			return String();
	}
	if (p_type != "vec" + itos(n)) {
		return String();
	}
	String t = p_type + "(";
	for (int i = 0; i < n; i++) {
		if (i > 0) {
			t += ", ";
		}
		if (!write_float(v[i], t)) {
			return String();
		}
	}
	return t + ")";
}

} // namespace

void WaterSettledShader::clear() {
	uniforms.clear();
	source = String();
	constants = 0;
}

void WaterSettledShader::read(const String &p_source) {
	HashSet<StringName> changing;
	for (const Uniform &u : uniforms) {
		if (u.changes) {
			changing.insert(u.name);
		}
	}
	clear();
	source = p_source;
	static const char *types[] = { "bool", "int", "float", "vec2", "vec3", "vec4" };
	int at = 0;
	while (true) {
		at = source.find("uniform ", at);
		if (at < 0) {
			break;
		}
		const int from = at;
		at += 8;
		if (from > 0 && source[from - 1] != '\n') {
			continue; // a comment's word, or global and instance uniforms: set elsewhere
		}
		const int end = source.find_char(';', from);
		if (end < 0) {
			break;
		}
		const String declared = source.substr(at, end - at);
		const int equals = declared.find_char('=');
		const String head = equals < 0 ? declared : declared.substr(0, equals);
		if (head.contains_char('[') || head.contains("source_color") || head.contains_char('\n')) {
			continue;
		}
		const Vector<String> words = head.get_slicec(':', 0).split_spaces();
		if (words.size() != 2) {
			continue;
		}
		for (const char *type : types) {
			if (words[0] == type) {
				Uniform u;
				u.name = words[1];
				u.type = words[0];
				u.fallback = equals < 0 ? String() : declared.substr(equals + 1).strip_edges();
				u.from = from;
				u.to = end + 1;
				u.changes = changing.has(u.name);
				uniforms.push_back(u);
				break;
			}
		}
	}
}

void WaterSettledShader::leave_open(const StringName &p_name, bool p_for_good) {
	for (Uniform &u : uniforms) {
		if (u.name == p_name) {
			(p_for_good ? u.changes : u.late) = true;
			return;
		}
	}
}

void WaterSettledShader::leave_open_group(const String &p_prefix) {
	for (Uniform &u : uniforms) {
		if (String(u.name).begins_with(p_prefix)) {
			u.changes = true;
		}
	}
}

bool WaterSettledShader::look(const Ref<ShaderMaterial> &p_material, bool p_first) {
	bool changed = false;
	for (Uniform &u : uniforms) {
		if (u.changes && !p_first) {
			continue;
		}
		const Variant now = p_material->get_shader_parameter(u.name);
		if (now != u.seen) {
			u.seen = now;
			if (p_first) {
				continue;
			}
			if (u.late && !u.arrived && !u.constant) {
				u.arrived = true; // the value it waited for
				continue;
			}
			u.changes = true;
			changed = changed || u.constant;
		}
	}
	return changed;
}

String WaterSettledShader::make(bool p_draft) {
	StringBuilder s;
	int at = 0;
	constants = 0;
	for (Uniform &u : uniforms) {
		u.constant = false;
		if (u.changes || (p_draft && u.late) || !is_plain(u.seen)) {
			continue;
		}
		String value;
		if (u.seen.get_type() != Variant::NIL) {
			value = write_value(u.type, u.seen);
		} else if (!u.fallback.is_empty()) {
			value = u.fallback;
		} else { // never set: zero
			value = write_value(u.type, u.type == "vec2" ? Variant(Vector2()) : (u.type == "vec3" ? Variant(Vector3()) : (u.type == "vec4" ? Variant(Vector4()) : Variant(0))));
		}
		if (value.is_empty()) {
			continue;
		}
		s += source.substr(at, u.from - at);
		s += "const " + u.type + " " + String(u.name) + " = " + value + ";";
		at = u.to;
		u.constant = true;
		constants++;
	}
	s += source.substr(at);
	return s.as_string();
}
