/**************************************************************************/
/*  scan_texture_bc7.cpp                                                  */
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

#include "scan_texture_bc7.h"

#include "world_cache.h"

#include "core/config/project_settings.h"
#include "core/os/mutex.h"
#include "core/os/os.h"
#include "servers/rendering/rendering_device.h"

// The key holds this version instead of the build's code fingerprint (WorldCacheKey::CODE_KEY_STAGE_VERSION), so the
// compressed scans survive rebuilds. Bump it when the compressor (thirdparty/cvtt, modules/cvtt) or how this file calls
// it changes, so pieces of the old output are not read.
static constexpr uint32_t SCAN_BC7_VERSION = 1;

static Mutex scan_stats_mutex;
static ScanTextureStats scan_stats;

ScanTextureStats scan_texture_get_stats() {
	MutexLock lock(scan_stats_mutex);
	return scan_stats;
}

void scan_texture_print_stats(const String &p_who) {
	const ScanTextureStats s = scan_texture_get_stats();
	print_line(vformat("%s: scans BC7 %d compressed (%.1f s), %d from the world cache, %d uncompressed; %.0f MB as RGBA8 -> %.0f MB.",
			p_who, s.compressed, s.compress_seconds, s.cached, s.uncompressed, double(s.bytes_before) / 1048576.0, double(s.bytes_after) / 1048576.0));
}

static bool _scan_bc7_wanted() {
	if (!bool(GLOBAL_GET("rendering/textures/scans/compress"))) {
		return false;
	}
	RenderingDevice *rd = RenderingDevice::get_singleton();
	// The Compatibility renderer and devices without BC (mobile) keep the scan as it is.
	return rd != nullptr && rd->texture_is_format_supported_for_usage(RD::DATA_FORMAT_BC7_UNORM_BLOCK, RD::TEXTURE_USAGE_SAMPLING_BIT) && rd->texture_is_format_supported_for_usage(RD::DATA_FORMAT_BC7_SRGB_BLOCK, RD::TEXTURE_USAGE_SAMPLING_BIT);
}

Ref<ImageTexture> scan_texture_create(const Ref<Image> &p_image) {
	ERR_FAIL_COND_V(p_image.is_null() || p_image->is_empty(), Ref<ImageTexture>());
	if (p_image->is_compressed() || !_scan_bc7_wanted()) {
		MutexLock lock(scan_stats_mutex);
		scan_stats.uncompressed++;
		return ImageTexture::create_from_image(p_image);
	}
	Ref<Image> img = p_image;
	if (img->get_format() != Image::FORMAT_RGBA8 && img->get_format() != Image::FORMAT_RGB8) {
		// L8 and the like: BC7 takes 8-bit colour (the shader reads the same channels, an L8 texel is grey in each).
		img = img->duplicate();
		img->convert(Image::FORMAT_RGBA8);
	}
	const bool mipmaps = img->has_mipmaps();
	const int w = img->get_width();
	const int h = img->get_height();
	// The device stores RGB8 as RGBA8 (no 24-bit sampled format on desktop GPUs).
	const uint64_t before = Image::get_image_data_size(w, h, Image::FORMAT_RGBA8, mipmaps);
	const int64_t after = Image::get_image_data_size(w, h, Image::FORMAT_BPTC_RGBA, mipmaps);

	const bool cache = WorldCache::is_enabled();
	String name;
	if (cache) {
		WorldCacheKey key("scan_bc7", WorldCacheKey::CODE_KEY_STAGE_VERSION);
		key.value(SCAN_BC7_VERSION);
		key.value(int32_t(w));
		key.value(int32_t(h));
		key.value(int32_t(img->get_format()));
		key.value(uint8_t(mipmaps));
		const Vector<uint8_t> src = img->get_data();
		key.bytes(src.ptr(), src.size());
		name = key.finish();
		Vector<uint8_t> data;
		if (WorldCache::load_any("scan_bc7", name, data) && data.size() == after) {
			{
				MutexLock lock(scan_stats_mutex);
				scan_stats.cached++;
				scan_stats.bytes_before += before;
				scan_stats.bytes_after += after;
			}
			return ImageTexture::create_from_image(Image::create_from_data(w, h, mipmaps, Image::FORMAT_BPTC_RGBA, data));
		}
	}
	if (Image::_image_compress_bptc_func == nullptr) {
		// A build without a BC7 compressor (export templates without cvtt_export_templates) and no cached copy.
		MutexLock lock(scan_stats_mutex);
		scan_stats.uncompressed++;
		return ImageTexture::create_from_image(p_image);
	}
	const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	Ref<Image> c = img->duplicate();
	// Generic source: every channel kept as it is (normal maps keep their z, detail encodings their three channels).
	if (c->compress(Image::COMPRESS_BPTC, Image::COMPRESS_SOURCE_GENERIC) != OK || c->get_format() != Image::FORMAT_BPTC_RGBA) {
		MutexLock lock(scan_stats_mutex);
		scan_stats.uncompressed++;
		return ImageTexture::create_from_image(p_image);
	}
	const double secs = double(OS::get_singleton()->get_ticks_usec() - t0) / 1000000.0;
	if (cache) {
		const Vector<uint8_t> out = c->get_data();
		WorldCache::store("scan_bc7", name, out.ptr(), out.size());
	}
	{
		MutexLock lock(scan_stats_mutex);
		scan_stats.compressed++;
		scan_stats.compress_seconds += secs;
		scan_stats.bytes_before += before;
		scan_stats.bytes_after += after;
	}
	return ImageTexture::create_from_image(c);
}
