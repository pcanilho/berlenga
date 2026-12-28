/**************************************************************************/
/*  metal_enums.h                                                         */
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

// The values of Metal's enums that a baked shader's reflection holds. Where there is no Metal SDK (the shader baker of
// the Linux and Windows editors), they are copies of metal-cpp's, which are part of Metal's ABI and never change.

#ifdef __APPLE__

#include <Metal/Metal.hpp>

#else

#include <cstdint>

namespace MTL {

enum DataType : uint32_t {
	DataTypeTexture = 58,
	DataTypeSampler = 59,
	DataTypePointer = 60,
};

enum TextureType : uint32_t {
	TextureType1D = 0,
	TextureType1DArray = 1,
	TextureType2D = 2,
	TextureType2DArray = 3,
	TextureType2DMultisample = 4,
	TextureTypeCube = 5,
	TextureTypeCubeArray = 6,
	TextureType3D = 7,
	TextureType2DMultisampleArray = 8,
	TextureTypeTextureBuffer = 9,
};

enum BindingAccess : uint32_t {
	BindingAccessReadOnly = 0,
	BindingAccessReadWrite = 1,
	BindingAccessWriteOnly = 2,
};

enum ResourceUsage : uint32_t {
	ResourceUsageRead = 1,
	ResourceUsageWrite = 2,
};

} //namespace MTL

#endif // __APPLE__
