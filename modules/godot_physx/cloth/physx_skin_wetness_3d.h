/**************************************************************************/
/*  physx_skin_wetness_3d.h                                               */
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

#include "cloth_wetness.h"

#include "core/templates/local_vector.h"
#include "scene/3d/node_3d.h"

// Water on a body's skin (docs/ideas/wet-skin.md): rain leaves drops on it, wading or swimming wets it up to the
// waterline, and both dry by evaporation from the warm skin. The same model as worn cloth (ClothWetness: rain from the
// weather with a roof ray and an upright figure's catch, the water contract's height for wading, Penman's drying),
// with skin's own figures: it holds 5 to 7 uL/cm2 after immersion (Gujral et al. 2011, Risk Analysis 31:1271) and
// evaporates from one face at the skin's temperature. The state reaches every GeometryInstance3D under body_root as
// the instance uniform body_wet (slot 15), which BaseMaterial3D wetness_body reads in raster and path tracing.
class PhysXSkinWetness3D : public Node3D {
	GDCLASS(PhysXSkinWetness3D, Node3D);

	NodePath body_root = NodePath("..");
	float skin_capacity = 0.06f; // kg/m2 when soaked (6 uL/cm2)
	float skin_temperature = 33.0f; // C
	bool weather_wetting = true;

	ClothWetness wet;
	LocalVector<ObjectID> targets;
	double targets_age = 1.0e9;
	Vector4 sent = Vector4(-1.0f, -1.0f, -1.0f, -1.0f);

	void _refresh_targets();
	void _collect(Node *p_node);
	AABB _body_box() const;
	void _send(bool p_force);
	void _step(double p_delta);

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	void set_body_root(const NodePath &p_path);
	NodePath get_body_root() const { return body_root; }
	void set_skin_capacity(float p_kg_m2);
	float get_skin_capacity() const { return skin_capacity; }
	void set_skin_temperature(float p_celsius);
	float get_skin_temperature() const { return skin_temperature; }
	void set_weather_wetting(bool p_enable);
	bool is_weather_wetting() const { return weather_wetting; }

	// The rain's water, 0 dry .. 1 soaked; set it to wet the body at once (a bucket, a splash, climbing out of a pool).
	void set_wetness(float p_wetness);
	float get_wetness() const { return wet.wetness; }
	// The band waded or swum through: its top (world y, very low when none) and its water (0..1).
	float get_wade_line() const { return wet.wade_line; }
	float get_wade_wetness() const { return wet.wade_wet; }
	// Wets the body up to a world height at once, as wading there for a moment would.
	void soak_to(float p_world_y);
	void dry();
};
