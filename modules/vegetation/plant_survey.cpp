/**************************************************************************/
/*  plant_survey.cpp                                                      */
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

#include "plant_survey.h"

#include "core/object/class_db.h"

void PlantSurvey::add_plant(const Vector3 &p_position, float p_height, float p_crown_radius, int p_kind) {
	ERR_FAIL_COND_MSG(!(p_height > 0.0f), "A known plant needs a height over 0 m.");
	records.push_back(Vector4(p_position.x, p_position.z, p_height, MAX(p_crown_radius, 0.0f)));
	kinds.push_back(p_kind);
	emit_changed();
}

void PlantSurvey::clear() {
	records.clear();
	kinds.clear();
	emit_changed();
}

Vector3 PlantSurvey::get_position(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, records.size(), Vector3());
	return Vector3(records[p_index].x, 0.0f, records[p_index].y);
}

float PlantSurvey::get_height(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, records.size(), 0.0f);
	return records[p_index].z;
}

float PlantSurvey::get_crown_radius(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, records.size(), 0.0f);
	return records[p_index].w;
}

int PlantSurvey::get_kind(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, records.size(), -1);
	return p_index < kinds.size() ? kinds[p_index] : 0;
}

int PlantSurvey::get_species_of(int p_index) const {
	const int k = get_kind(p_index);
	if (kind_species.is_empty()) {
		return k;
	}
	return k >= 0 && k < kind_species.size() ? kind_species[k] : -1;
}

void PlantSurvey::set_records(const PackedVector4Array &p_records) {
	records = p_records;
	emit_changed();
}

void PlantSurvey::set_kinds(const PackedInt32Array &p_kinds) {
	kinds = p_kinds;
	emit_changed();
}

void PlantSurvey::set_kind_species(const PackedInt32Array &p_map) {
	kind_species = p_map;
	emit_changed();
}

void PlantSurvey::set_min_height(float p_height) {
	min_height = MAX(p_height, 0.0f);
	emit_changed();
}

void PlantSurvey::set_complete(bool p_complete) {
	complete = p_complete;
	emit_changed();
}

void PlantSurvey::set_area(const Rect2 &p_area) {
	area = p_area;
	emit_changed();
}

void PlantSurvey::set_complete_margin(float p_margin) {
	complete_margin = MAX(p_margin, 0.0f);
	emit_changed();
}

Rect2 PlantSurvey::get_bounds() const {
	if (records.is_empty()) {
		return Rect2();
	}
	Rect2 r(records[0].x, records[0].y, 0.0f, 0.0f);
	for (int i = 1; i < records.size(); i++) {
		r.expand_to(Vector2(records[i].x, records[i].y));
	}
	return r;
}

Rect2 PlantSurvey::get_complete_area() const {
	if (area.has_area()) {
		return area;
	}
	return records.is_empty() ? Rect2() : get_bounds().grow(complete_margin);
}

void PlantSurvey::_bind_methods() {
	ClassDB::bind_method(D_METHOD("add_plant", "position", "height", "crown_radius", "kind"), &PlantSurvey::add_plant, DEFVAL(0.0f), DEFVAL(0));
	ClassDB::bind_method(D_METHOD("clear"), &PlantSurvey::clear);
	ClassDB::bind_method(D_METHOD("get_count"), &PlantSurvey::get_count);
	ClassDB::bind_method(D_METHOD("get_position", "index"), &PlantSurvey::get_position);
	ClassDB::bind_method(D_METHOD("get_height", "index"), &PlantSurvey::get_height);
	ClassDB::bind_method(D_METHOD("get_crown_radius", "index"), &PlantSurvey::get_crown_radius);
	ClassDB::bind_method(D_METHOD("get_kind", "index"), &PlantSurvey::get_kind);
	ClassDB::bind_method(D_METHOD("get_species_of", "index"), &PlantSurvey::get_species_of);
	ClassDB::bind_method(D_METHOD("get_bounds"), &PlantSurvey::get_bounds);
	ClassDB::bind_method(D_METHOD("get_complete_area"), &PlantSurvey::get_complete_area);
	ClassDB::bind_method(D_METHOD("set_records", "records"), &PlantSurvey::set_records);
	ClassDB::bind_method(D_METHOD("get_records"), &PlantSurvey::get_records);
	ClassDB::bind_method(D_METHOD("set_kinds", "kinds"), &PlantSurvey::set_kinds);
	ClassDB::bind_method(D_METHOD("get_kinds"), &PlantSurvey::get_kinds);
	ClassDB::bind_method(D_METHOD("set_kind_species", "map"), &PlantSurvey::set_kind_species);
	ClassDB::bind_method(D_METHOD("get_kind_species"), &PlantSurvey::get_kind_species);
	ClassDB::bind_method(D_METHOD("set_min_height", "height"), &PlantSurvey::set_min_height);
	ClassDB::bind_method(D_METHOD("get_min_height"), &PlantSurvey::get_min_height);
	ClassDB::bind_method(D_METHOD("set_complete", "complete"), &PlantSurvey::set_complete);
	ClassDB::bind_method(D_METHOD("is_complete"), &PlantSurvey::is_complete);
	ClassDB::bind_method(D_METHOD("set_area", "area"), &PlantSurvey::set_area);
	ClassDB::bind_method(D_METHOD("get_area"), &PlantSurvey::get_area);
	ClassDB::bind_method(D_METHOD("set_complete_margin", "margin"), &PlantSurvey::set_complete_margin);
	ClassDB::bind_method(D_METHOD("get_complete_margin"), &PlantSurvey::get_complete_margin);
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_VECTOR4_ARRAY, "records"), "set_records", "get_records");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_INT32_ARRAY, "kinds"), "set_kinds", "get_kinds");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_INT32_ARRAY, "kind_species"), "set_kind_species", "get_kind_species");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "min_height", PROPERTY_HINT_RANGE, "0,50,0.1,or_greater,suffix:m"), "set_min_height", "get_min_height");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "complete"), "set_complete", "is_complete");
	ADD_PROPERTY(PropertyInfo(Variant::RECT2, "area", PROPERTY_HINT_NONE, "suffix:m"), "set_area", "get_area");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "complete_margin", PROPERTY_HINT_RANGE, "0,100,0.1,or_greater,suffix:m"), "set_complete_margin", "get_complete_margin");
}
