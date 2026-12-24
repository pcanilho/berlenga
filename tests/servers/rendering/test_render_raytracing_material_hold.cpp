/**************************************************************************/
/*  test_render_raytracing_material_hold.cpp                              */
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

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_render_raytracing_material_hold)

#ifdef RD_ENABLED

#include "servers/rendering/renderer_rd/forward_clustered/render_raytracing_material_hold.h"

namespace TestRenderRaytracingMaterialHold {

constexpr uint64_t SEC = 1000000;

TEST_CASE("[RenderRaytracing] A view starts raster until none of its materials waits") {
	RTMaterialHold hold;
	CHECK_FALSE(hold.update(0, 0, UINT32_MAX, 1, 0)); // Nothing to draw yet.
	CHECK(hold.update(100, 1, 7, 8, SEC)); // One leaf material of a hundred instances.
	CHECK(hold.is_holding());
	CHECK(hold.update(100, 1, 7, 8, 60 * SEC));
	CHECK_FALSE(hold.update(100, 0, UINT32_MAX, 8, 61 * SEC));
	CHECK_FALSE(hold.is_holding());
}

TEST_CASE("[RenderRaytracing] A traced view stays traced when a few materials arrive, not when its scene is swapped") {
	RTMaterialHold hold;
	CHECK_FALSE(hold.update(100, 0, UINT32_MAX, 8, 0));
	CHECK_FALSE(hold.update(101, 1, 8, 9, SEC));
	CHECK_FALSE(hold.update(124, 24, 8, 32, 2 * SEC));
	CHECK(hold.update(100, 25, 8, 33, 3 * SEC)); // A quarter waits.
	CHECK(hold.update(100, 3, 8, 33, 4 * SEC)); // Until they are all there.
	CHECK_FALSE(hold.update(100, 0, UINT32_MAX, 33, 5 * SEC));
	CHECK(hold.update(300, 2, 33, 35, 6 * SEC)); // Three times the instances: another scene.
	CHECK_FALSE(hold.update(300, 0, UINT32_MAX, 35, 7 * SEC));
	CHECK(hold.update(100, 2, 35, 37, 8 * SEC)); // A third of them: another one.
}

TEST_CASE("[RenderRaytracing] A scene that keeps bringing materials is traced once the first of them are linked") {
	RTMaterialHold hold;
	CHECK(hold.update(100, 50, 1, 10, 0));
	CHECK(hold.update(200, 100, 1, 20, SEC / 2)); // Still arriving: waited for as well.
	CHECK(hold.update(200, 20, 10, 25, 5 * SEC)); // 10 to 19 came in the first second.
	CHECK(hold.update(200, 60, 20, 30, 9 * SEC)); // Those are linked, but too many wait.
	CHECK_FALSE(hold.update(200, 5, 28, 31, 12 * SEC));
	CHECK_FALSE(hold.update(210, 5, 30, 33, 13 * SEC));
}

} // namespace TestRenderRaytracingMaterialHold

#endif // RD_ENABLED
