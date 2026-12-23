/**************************************************************************/
/*  godot_physx_compute_needs.h                                           */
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

#include "core/string/ustring.h"
#include "servers/rendering/rendering_device.h"

// What a compute solver needs that a device lacks, in words for a warning ("" when it can run). Vulkan only promises
// 4 storage buffers a shader stage; phones have 24 (Adreno 5xx and 6xx) or 35 and more (the Android Vulkan Profile
// 2025), below what one more buffer in a solver may need. Without the check, making the pipeline fails with a driver
// error, or crashes in the driver, and nothing says which feature is off.
// p_glsl: the solver's shader source, whose storage buffers and images are counted (each is declared on a line of its own).
inline String godot_physx_missing_for_compute(RenderingDevice *p_rd, const String &p_glsl) {
	if (p_rd == nullptr) {
		return "a RenderingDevice (the Mobile or Forward+ renderer; Compatibility has none)";
	}
	const uint64_t need_buffers = p_glsl.count("std430)") - p_glsl.count("push_constant, std430)");
	const uint64_t need_images = p_glsl.count(" image2D ") + p_glsl.count(" uimage2D ");
	const uint64_t buffers = MIN(p_rd->limit_get(RenderingDevice::LIMIT_MAX_STORAGE_BUFFERS_PER_SHADER_STAGE), p_rd->limit_get(RenderingDevice::LIMIT_MAX_STORAGE_BUFFERS_PER_UNIFORM_SET));
	if (buffers < need_buffers) {
		return vformat("storage buffers: a shader needs %d, the GPU binds %d", need_buffers, buffers);
	}
	const uint64_t images = MIN(p_rd->limit_get(RenderingDevice::LIMIT_MAX_STORAGE_IMAGES_PER_SHADER_STAGE), p_rd->limit_get(RenderingDevice::LIMIT_MAX_STORAGE_IMAGES_PER_UNIFORM_SET));
	if (images < need_images) {
		return vformat("storage images: a shader needs %d, the GPU binds %d", need_images, images);
	}
	return String();
}
