/**************************************************************************/
/*  shader_replacement.h                                                  */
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

#include "core/object/ref_counted.h"
#include "core/object/worker_thread_pool.h"
#include "core/templates/local_vector.h"
#include "core/templates/safe_refcount.h"
#include "scene/resources/mesh.h"
#include "scene/resources/shader.h"

// Gives what is on screen another shader during play without a freeze: the new shader compiles on worker threads, the
// renderer compiles the pipelines (and the path tracer's hit group) everything drawn with the old one needs, and only
// then is the owner told to switch. The old shader stays on screen meanwhile. For something that comes into play for the
// first time (add_for_mesh()) nothing older is on screen: its owner holds it back until told. Several shaders added to one replacement
// are ready together. Used once: cancel() and start another to ask for something else.
// Docs: docs/ideas/pipeline-precompilation.md, "Shaders that change during play".
class ShaderReplacement : public RefCounted {
	GDCLASS(ShaderReplacement, RefCounted);

	struct Item {
		Ref<Shader> shader;
		String code; // given to the shader on the worker when not empty
		RID replaced;
		Ref<Mesh> mesh; // instead of replaced
		bool traced = true;
	};
	LocalVector<Item> items;
	Callable ready;
	WorkerThreadPool::TaskID task = WorkerThreadPool::INVALID_TASK_ID;
	uint32_t waiting = 0;
	bool pending = false;

	// From start() until all its shaders can be drawn with. One that is cancelled, or that its owner let go of, stays here
	// till then too: freeing a shader waits for its compiles, which would hold the frame.
	static LocalVector<Ref<ShaderReplacement>> running;
	static BinaryMutex running_mutex;
	static SafeFlag closing;
	static SafeNumeric<uint32_t> in_flight; // started, _compiled() not called yet

	void _run(Ref<ShaderReplacement> p_self);
	void _compiled(const Ref<ShaderReplacement> &p_self);
	void _item_ready();
	void _over();

public:
	// p_shader is to draw what the shader p_replaced draws now. With p_code, a new shader nobody else uses yet: it is
	// given that code on the worker, as reading a long source takes a while too.
	void add(const Ref<Shader> &p_shader, RID p_replaced, const String &p_code = String());
	// p_shader is to draw this mesh, which is not on screen yet. p_traced: a path traced view traces it, and does not
	// only draw it over (a next pass, a full screen pass).
	void add_for_mesh(const Ref<Shader> &p_shader, const Ref<Mesh> &p_mesh, bool p_traced, const String &p_code = String());
	// p_ready is called on the main thread, once, when all of them can be drawn with.
	void start(const Callable &p_ready);
	// p_ready is not called any more. Letting go of the last reference does the same.
	void cancel();
	bool is_pending() const { return pending; }
	Ref<Shader> get_shader(uint32_t p_index) const;

	// False where a frame must show what was asked for in that frame (movie writing): switch at once there.
	static bool is_wanted();

	// At exit, while the rendering server is still there: waits for what the workers are at and drops it.
	static void finish();

	~ShaderReplacement();
};
