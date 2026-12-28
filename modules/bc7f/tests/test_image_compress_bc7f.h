/**************************************************************************/
/*  test_image_compress_bc7f.h                                            */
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

#include "../image_compress_bc7f.h"

#include "tests/test_macros.h"

namespace TestImageCompressBC7F {

// Soft colours with a hard edge, as a baked leaf has: opaque left half, coverage falling off in the right one.
static Ref<Image> make_picture(int p_width, int p_height) {
	Ref<Image> img = Image::create_empty(p_width, p_height, false, Image::FORMAT_RGBA8);
	for (int y = 0; y < p_height; y++) {
		for (int x = 0; x < p_width; x++) {
			const float vein = Math::abs(Math::sin(x * 0.21f + y * 0.13f));
			const float alpha = x < p_width / 2 ? 1.0f : 1.0f - float(x - p_width / 2) / float(p_width);
			img->set_pixel(x, y, Color(0.2f + 0.15f * vein, 0.35f + 0.2f * vein, (x + y) % 37 < 18 ? 0.1f : 0.25f, alpha));
		}
	}
	return img;
}

TEST_CASE("[Image][BC7F] A picture with mipmaps comes back close to its source") {
	const Ref<Image> source = make_picture(96, 64);
	source->generate_mipmaps();
	Ref<Image> img = source->duplicate();
	REQUIRE(image_compress_bc7f(img.ptr()) == OK);
	CHECK(img->get_format() == Image::FORMAT_BPTC_RGBA);
	CHECK(img->has_mipmaps());
	CHECK(img->get_size() == source->get_size());
	if (!Image::_image_decompress_bc) {
		return; // No decoder in this build.
	}
	REQUIRE(img->decompress() == OK);
	img->convert(Image::FORMAT_RGBA8);
	const Vector<uint8_t> a = source->get_data();
	const Vector<uint8_t> b = img->get_data();
	REQUIRE(a.size() == b.size());
	double error = 0.0;
	bool opaque_kept = true;
	for (int i = 0; i < a.size(); i++) {
		const double d = double(a[i]) - double(b[i]);
		error += d * d;
		if (i % 4 == 3 && i / 4 < 96 * 64 && (i / 4) % 96 < 48) {
			opaque_kept = opaque_kept && b[i] == 255;
		}
	}
	const double psnr = 10.0 * Math::log(255.0 * 255.0 / MAX(error / a.size(), 1e-9)) / Math::log(10.0);
	CHECK_MESSAGE(psnr > 42.0, vformat("%.1f dB", psnr));
	CHECK_MESSAGE(opaque_kept, "An opaque block keeps an alpha of 255.");
}

TEST_CASE("[Image][BC7F] Formats and sizes") {
	SUBCASE("Edges that are no multiple of four are padded to whole blocks") {
		Ref<Image> img = make_picture(30, 17);
		REQUIRE(image_compress_bc7f(img.ptr()) == OK);
		CHECK(img->get_size() == Size2i(32, 20));
	}
	SUBCASE("A tiny picture") {
		Ref<Image> img = make_picture(2, 1);
		REQUIRE(image_compress_bc7f(img.ptr()) == OK);
		CHECK(img->get_size() == Size2i(2, 1));
		CHECK(img->get_format() == Image::FORMAT_BPTC_RGBA);
	}
	SUBCASE("Grey") {
		Ref<Image> img = make_picture(32, 32);
		img->convert(Image::FORMAT_L8);
		REQUIRE(image_compress_bc7f(img.ptr()) == OK);
		CHECK(img->get_format() == Image::FORMAT_BPTC_RGBA);
	}
	SUBCASE("A picture already compressed is refused") {
		Ref<Image> img = make_picture(32, 32);
		REQUIRE(image_compress_bc7f(img.ptr()) == OK);
		ERR_PRINT_OFF;
		CHECK(image_compress_bc7f(img.ptr()) != OK);
		ERR_PRINT_ON;
	}
}

} // namespace TestImageCompressBC7F
