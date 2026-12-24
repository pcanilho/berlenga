/**************************************************************************/
/*  render_raytracing_material_hold.h                                     */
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

#pragma once

#include "core/typedefs.h"

// Whether a view is drawn raster while its materials' hit shaders compile in the background
// (docs/ideas/pipeline-precompilation.md, "What a player sees while hit shaders compile").
//
// A material whose hit shader isn't linked yet can't be traced: an opaque one gets a stand-in's look, one that discards
// or blends (leaves, grass, water) is left out. The raster picture has them all, so a view that starts, or whose scene
// is swapped, stays raster until the traced picture is whole. A few materials that arrive during play don't send a
// traced view back to raster: the change of light on the whole screen would show more than they do.
class RTMaterialHold {
	// The materials a hold waits for in any case are those that came in its first second: a scene that never stops
	// bringing new ones would never be traced otherwise.
	static constexpr uint64_t GATHER_USEC = 1000000;

	bool holding = false;
	bool traced = false; // The view has shown a traced picture.
	uint32_t whole_instances = 0; // How many instances it held when last nothing waited.
	uint32_t slots = 0; // Hit group slots below this one are waited for in any case.
	uint64_t begin_usec = 0;

	// Whether so many instances have come or gone that they may be another scene's.
	bool _is_new_scene(uint32_t p_instances) const { return p_instances > uint64_t(whole_instances) * 2 || uint64_t(p_instances) * 2 < whole_instances; }

public:
	uint64_t new_surfaces_seen = 0; // SceneShaderRaytracing::get_new_material_surfaces() as of the view's last frame.

	bool is_holding() const { return holding; }

	// p_waiting of the view's p_instances have a surface whose hit shader isn't linked, the lowest of whose slots is
	// p_first_waiting_slot, out of p_slots. Returns whether to draw this frame raster.
	bool update(uint32_t p_instances, uint32_t p_waiting, uint32_t p_first_waiting_slot, uint32_t p_slots, uint64_t p_now_usec) {
		if (p_waiting == 0) {
			holding = false;
			traced = traced || p_instances > 0;
			whole_instances = p_instances;
			return false;
		}
		const bool large = uint64_t(p_waiting) * 4 >= p_instances || _is_new_scene(p_instances);
		if (!holding) {
			if (traced && !large) {
				return false;
			}
			holding = true;
			slots = p_slots;
			begin_usec = p_now_usec;
			return true;
		}
		if (p_now_usec - begin_usec < GATHER_USEC) {
			slots = p_slots;
		}
		if (p_first_waiting_slot < slots || uint64_t(p_waiting) * 4 >= p_instances) {
			return true;
		}
		holding = false;
		traced = true;
		whole_instances = p_instances;
		return false;
	}
};
