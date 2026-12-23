/**************************************************************************/
/*  terrain_height_import.cpp                                             */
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

#include "terrain_height_import.h"

#include "core/io/compression.h"
#include "core/io/file_access.h"
#include "core/io/image.h"
#include "core/math/math_funcs.h"

namespace TerrainHeightImport {

namespace {

uint32_t be32(const uint8_t *p) {
	return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | uint32_t(p[3]);
}

int paeth(int a, int b, int c) {
	const int p = a + b - c;
	const int pa = Math::abs(p - a), pb = Math::abs(p - b), pc = Math::abs(p - c);
	return (pa <= pb && pa <= pc) ? a : (pb <= pc ? b : c);
}

// A 16-bit PNG by hand (Godot's loader reduces 16-bit to 8): IHDR, the IDAT stream inflated, the five scanline
// filters undone (PNG specification, W3C 2003, sections 9 and 11). Non-interlaced only.
bool load_png16(const Vector<uint8_t> &p_data, Grid &r_grid, String &r_error, bool &r_not16) {
	r_not16 = false;
	const uint8_t *d = p_data.ptr();
	const int64_t size = p_data.size();
	static const uint8_t sig[8] = { 137, 80, 78, 71, 13, 10, 26, 10 };
	if (size < 33 || memcmp(d, sig, 8) != 0) {
		r_error = "not a PNG file";
		return false;
	}
	int w = 0, h = 0, depth = 0, colour = 0, interlace = 0;
	Vector<uint8_t> idat;
	int64_t pos = 8;
	while (pos + 12 <= size) {
		const uint32_t len = be32(d + pos);
		const uint8_t *type = d + pos + 4;
		const uint8_t *body = d + pos + 8;
		if (pos + 12 + int64_t(len) > size) {
			r_error = "truncated PNG chunk";
			return false;
		}
		if (memcmp(type, "IHDR", 4) == 0 && len >= 13) {
			w = int(be32(body));
			h = int(be32(body + 4));
			depth = body[8];
			colour = body[9];
			interlace = body[12];
		} else if (memcmp(type, "IDAT", 4) == 0) {
			const int64_t at = idat.size();
			idat.resize(at + len);
			memcpy(idat.ptrw() + at, body, len);
		} else if (memcmp(type, "IEND", 4) == 0) {
			break;
		}
		pos += 12 + int64_t(len);
	}
	if (depth != 16) {
		r_not16 = true;
		return false;
	}
	int channels = 0;
	switch (colour) {
		case 0:
			channels = 1;
			break;
		case 2:
			channels = 3;
			break;
		case 4:
			channels = 2;
			break;
		case 6:
			channels = 4;
			break;
		default:
			r_error = "unsupported 16-bit PNG colour type";
			return false;
	}
	if (interlace != 0) {
		r_error = "interlaced PNG; export it without interlacing";
		return false;
	}
	if (w <= 0 || h <= 0 || int64_t(w) * h > 64LL * 1024 * 1024) {
		r_error = "bad PNG size";
		return false;
	}
	const int bpp = channels * 2;
	const int64_t stride = int64_t(w) * bpp;
	Vector<uint8_t> raw;
	raw.resize((stride + 1) * h);
	const int64_t got = Compression::decompress(raw.ptrw(), raw.size(), idat.ptr(), idat.size(), Compression::MODE_DEFLATE);
	if (got != raw.size()) {
		r_error = "PNG image data did not inflate to its size";
		return false;
	}
	uint8_t *rw = raw.ptrw();
	for (int y = 0; y < h; y++) {
		uint8_t *line = rw + y * (stride + 1);
		const int filter = line[0];
		uint8_t *cur = line + 1;
		const uint8_t *prev = y > 0 ? rw + (y - 1) * (stride + 1) + 1 : nullptr;
		for (int64_t i = 0; i < stride; i++) {
			const int a = i >= bpp ? cur[i - bpp] : 0;
			const int b = prev ? prev[i] : 0;
			const int c = (prev && i >= bpp) ? prev[i - bpp] : 0;
			int v = cur[i];
			switch (filter) {
				case 0:
					break;
				case 1:
					v += a;
					break;
				case 2:
					v += b;
					break;
				case 3:
					v += (a + b) >> 1;
					break;
				case 4:
					v += paeth(a, b, c);
					break;
				default:
					r_error = "bad PNG scanline filter";
					return false;
			}
			cur[i] = uint8_t(v & 0xff);
		}
	}
	r_grid.width = w;
	r_grid.height = h;
	r_grid.normalised = true;
	r_grid.values.resize(w * h);
	for (int y = 0; y < h; y++) {
		const uint8_t *cur = rw + y * (stride + 1) + 1;
		for (int x = 0; x < w; x++) {
			const uint8_t *px = cur + int64_t(x) * bpp;
			r_grid.values[y * w + x] = float((uint32_t(px[0]) << 8) | px[1]) / 65535.0f;
		}
	}
	return true;
}

bool load_raw(const Vector<uint8_t> &p_data, bool p_float, Grid &r_grid, String &r_error) {
	const int64_t bytes = p_float ? 4 : 2;
	const int64_t count = p_data.size() / bytes;
	const int side = int(Math::round(Math::sqrt(double(count))));
	if (count <= 0 || int64_t(side) * side != count || count * bytes != p_data.size()) {
		r_error = vformat("a raw heightmap must be square (%d bytes is not %d-byte samples on a square)", p_data.size(), bytes);
		return false;
	}
	const uint8_t *d = p_data.ptr();
	r_grid.width = side;
	r_grid.height = side;
	r_grid.normalised = !p_float;
	r_grid.values.resize(count);
	for (int64_t i = 0; i < count; i++) {
		if (p_float) {
			const uint32_t u = uint32_t(d[i * 4]) | (uint32_t(d[i * 4 + 1]) << 8) | (uint32_t(d[i * 4 + 2]) << 16) | (uint32_t(d[i * 4 + 3]) << 24);
			float f;
			memcpy(&f, &u, 4);
			r_grid.values[i] = f;
		} else {
			r_grid.values[i] = float(uint32_t(d[i * 2]) | (uint32_t(d[i * 2 + 1]) << 8)) / 65535.0f;
		}
	}
	return true;
}

} // namespace

bool load(const String &p_path, Grid &r_grid, String &r_error) {
	const String ext = p_path.get_extension().to_lower();
	if (ext == "r16" || ext == "raw" || ext == "r32") {
		const Vector<uint8_t> data = FileAccess::get_file_as_bytes(p_path);
		if (data.is_empty()) {
			r_error = "cannot read the file";
			return false;
		}
		return load_raw(data, ext == "r32", r_grid, r_error);
	}
	if (ext == "png") {
		const Vector<uint8_t> data = FileAccess::get_file_as_bytes(p_path);
		if (data.is_empty()) {
			r_error = "cannot read the file";
			return false;
		}
		bool not16 = false;
		if (load_png16(data, r_grid, r_error, not16)) {
			return true;
		}
		if (!not16) {
			return false;
		}
		r_error = String(); // an 8-bit PNG: Godot's loader (256 levels: terraces on any slope; export 16-bit)
	}
	Ref<Image> img;
	img.instantiate();
	if (img->load(p_path) != OK || img->is_empty()) {
		r_error = "cannot load the image";
		return false;
	}
	if (img->is_compressed()) {
		img->decompress();
	}
	const Image::Format f = img->get_format();
	const bool is_float = f == Image::FORMAT_RF || f == Image::FORMAT_RGF || f == Image::FORMAT_RGBF || f == Image::FORMAT_RGBAF || f == Image::FORMAT_RH || f == Image::FORMAT_RGH || f == Image::FORMAT_RGBH || f == Image::FORMAT_RGBAH;
	r_grid.width = img->get_width();
	r_grid.height = img->get_height();
	r_grid.normalised = !is_float;
	r_grid.values.resize(r_grid.width * r_grid.height);
	for (int y = 0; y < r_grid.height; y++) {
		for (int x = 0; x < r_grid.width; x++) {
			r_grid.values[y * r_grid.width + x] = img->get_pixel(x, y).r;
		}
	}
	return true;
}

float sample(const Grid &p_grid, double p_u, double p_v) {
	if (p_grid.width <= 0 || p_grid.height <= 0) {
		return 0.0f;
	}
	const double fx = CLAMP(p_u, 0.0, 1.0) * (p_grid.width - 1), fy = CLAMP(p_v, 0.0, 1.0) * (p_grid.height - 1);
	const int x0 = int(fx), y0 = int(fy);
	const int x1 = MIN(x0 + 1, p_grid.width - 1), y1 = MIN(y0 + 1, p_grid.height - 1);
	const double tx = fx - x0, ty = fy - y0;
	const float *v = p_grid.values.ptr();
	const double a = v[y0 * p_grid.width + x0] * (1.0 - tx) + v[y0 * p_grid.width + x1] * tx;
	const double b = v[y1 * p_grid.width + x0] * (1.0 - tx) + v[y1 * p_grid.width + x1] * tx;
	return float(a * (1.0 - ty) + b * ty);
}

} // namespace TerrainHeightImport
