/**************************************************************************/
/*  water_settled_shader.h                                                */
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

#include "core/templates/local_vector.h"
#include "scene/resources/material.h"
#include "scene/resources/shader.h"

// A material's settled uniforms as constants. A water shader chooses at run time between features by its uniforms: the
// ones a scene never uses still take registers and spill memory from every pixel, and a phone has few of either. Here
// each uniform that keeps still becomes a constant in a second source, for the shader compiler to drop what it rules out.
// Drivers do the same where they can (Mesa's inlinable uniforms; Crawford and O'Boyle, "Specialization Opportunities in
// Graphical Workloads", PACT 2019).
// A uniform that changes later goes back to being one, for good. Docs: docs/ideas/water.md, "Settled uniforms".
class WaterSettledShader {
	struct Uniform {
		StringName name;
		String type;
		String fallback; // its default in the source, empty = none
		int from = 0; // its declaration in the source
		int to = 0;
		Variant seen;
		bool changes = false;
		bool late = false; // set once the scene runs: no constant of a draft
		bool arrived = false; // that value came; the next one is a change
		bool constant = false; // of the source last made
	};
	LocalVector<Uniform> uniforms;
	String source;
	int constants = 0;

public:
	// The uniforms of a shader source that may become constants: single numbers and vectors, no textures or colours. Those
	// that changed under an earlier source stay out.
	void read(const String &p_source);
	bool is_read() const { return !source.is_empty(); }
	void clear();
	// These stay uniforms: for good, or in a draft.
	void leave_open(const StringName &p_name, bool p_for_good);
	void leave_open_group(const String &p_prefix); // for good
	// Notes the material's values. True when a constant of the source last made changed (p_first: the values to start from).
	bool look(const Ref<ShaderMaterial> &p_material, bool p_first);
	// The source with the uniforms that never changed as constants of the values last looked at. Only switches, whole
	// numbers and numbers of up to four digits: the same scene must give the same source on every run and every machine, or
	// a list of shaders compiled ahead misses it.
	String make(bool p_draft = false);
	int get_constants() const { return constants; }
	int get_uniforms() const { return uniforms.size(); }
};
