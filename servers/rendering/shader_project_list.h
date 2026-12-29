/**************************************************************************/
/*  shader_project_list.h                                                 */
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

#include "core/os/mutex.h"
#include "core/string/ustring.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/variant/typed_array.h"

// The shaders a play-through drew with, by their code (docs/ideas/mobile-loading.md). The shader baker compiles the
// materials saved in the project, but not what code writes at run time: a terrain's, grass's or sky's shader, a script's
// Shader. A launch with --record-shaders adds them to rendering/shader_compiler/shader_cache/project_list and the baker
// compiles that list too. It holds source, so it serves any platform and stays valid across engine builds.
class ShaderProjectList {
	static inline bool recording = false;
	static inline Mutex mutex;
	static inline HashSet<String> recorded;

	struct Compiled {
		String shader;
		int group = 0;
		String id;
		int64_t code_size = 0;
		int variants = 0;
	};
	static inline HashMap<String, Compiled> compiled; // Keeps the order of the first compiles.

	static String _get_path();
	static bool _read(const String &p_path, Vector<String> &r_codes);

public:
	static void set_recording(bool p_recording) { recording = p_recording; } // --record-shaders
	static void record(const String &p_code);
	// Adds what was recorded to the list. At exit.
	static void save();
	// The project's list, empty when there is none.
	static Vector<String> load();

	// What this launch compiled from source, neither baked nor cached (RenderingServer.get_compiled_shaders()): called
	// for each variant. p_id tells versions of one shader apart, and is their file's name in the shader cache.
	static void add_compiled(const String &p_shader, int p_group, const String &p_id, int64_t p_code_size);
	static TypedArray<Dictionary> get_compiled();
};
