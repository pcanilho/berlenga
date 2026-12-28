/**************************************************************************/
/*  empty_effect_maps.cpp                                                 */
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

#include "empty_effect_maps.h"

#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/templates/hash_map.h"
#include "servers/rendering/rendering_perf_features.h"
#include "servers/rendering/rendering_server.h"

namespace {
struct EffectMap {
	bool published = false;
	bool lies = true;
	int sent = -1; // What the global holds: -1 its default.
};
HashMap<StringName, EffectMap> maps;

void send() {
	const bool skip = GLOBAL_GET_CACHED(bool, "rendering/shading/skip_empty_effect_maps");
	int published = 0;
	int skipped = 0;
	String log;
	for (KeyValue<StringName, EffectMap> &E : maps) {
		EffectMap &m = E.value;
		const bool lies = m.lies || !skip;
		published += m.published ? 1 : 0;
		skipped += m.published && !lies ? 1 : 0;
		if (m.published) {
			log += vformat(" %s %s", String(E.key), lies ? "yes" : "no");
		}
		if (m.sent != int(lies)) {
			m.sent = int(lies);
			RenderingServer::get_singleton()->global_shader_parameter_set(E.key, lies);
		}
	}
	perf_feature_set(PERF_EFFECT_MAPS, published);
	perf_feature_set(PERF_EFFECT_MAPS_EMPTY, skipped);
	static String logged;
	if (log != logged) {
		logged = log;
		print_verbose("Effect maps with something on them:" + log);
	}
}
} // namespace

void EmptyEffectMaps::publish(const StringName &p_lies_global, bool p_published, bool p_lies) {
	if (maps.is_empty()) {
		// The setting may change while the weather stands still.
		ProjectSettings::get_singleton()->connect("settings_changed", callable_mp_static(&send));
	}
	EffectMap &m = maps[p_lies_global];
	if (m.sent >= 0 && m.published == p_published && m.lies == p_lies) {
		return;
	}
	m.published = p_published;
	m.lies = p_lies;
	send();
}
