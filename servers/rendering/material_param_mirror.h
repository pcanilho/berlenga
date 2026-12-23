/**************************************************************************/
/*  material_param_mirror.h                                               */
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
#include "core/string/string_name.h"
#include "core/templates/hash_map.h"
#include "core/templates/rid.h"
#include "core/variant/variant.h"

#include <atomic>

// The material parameters read back through RenderingServer.material_get_param(), kept on the callers' side. With the
// rendering server on its own thread each read stopped the caller until the server had run everything queued before
// it: the weather's few hundred sky parameters a frame turned a 45 ms frame into a 600 ms one. The first read of a
// parameter still asks the server; from then on material_set_param() updates the copy kept here and reads take it.
class MaterialParamMirror {
	struct Param {
		Variant value;
		bool known = false;
	};

	mutable BinaryMutex mutex;
	HashMap<RID, HashMap<StringName, Param>> materials;
	std::atomic<bool> used{ false }; // Nothing is mirrored before the first read.

public:
	// True with the value when it is known. Otherwise the caller asks the server and hands the answer to learn().
	bool read(RID p_material, const StringName &p_param, Variant &r_value) {
		MutexLock lock(mutex);
		used.store(true);
		Param &param = materials[p_material][p_param];
		if (param.known) {
			r_value = param.value;
		}
		return param.known;
	}

	// p_value came from the server. A value set since read() is newer and stays.
	void learn(RID p_material, const StringName &p_param, const Variant &p_value) {
		MutexLock lock(mutex);
		HashMap<StringName, Param> *params = materials.getptr(p_material);
		Param *param = params ? params->getptr(p_param) : nullptr;
		if (param && !param->known) {
			param->value = p_value;
			param->known = true;
		}
	}

	void set(RID p_material, const StringName &p_param, const Variant &p_value) {
		if (!used.load() || p_value.get_type() == Variant::OBJECT) { // The server refuses objects.
			return;
		}
		MutexLock lock(mutex);
		HashMap<StringName, Param> *params = materials.getptr(p_material);
		Param *param = params ? params->getptr(p_param) : nullptr;
		if (param) {
			// Arrays are shared: a copy, as the server keeps, or the caller's later edits would show.
			param->value = p_value.get_type() > Variant::OBJECT ? p_value.duplicate() : p_value;
			param->known = true;
		}
	}

	void forget(RID p_rid) {
		if (used.load()) {
			MutexLock lock(mutex);
			materials.erase(p_rid);
		}
	}
};
