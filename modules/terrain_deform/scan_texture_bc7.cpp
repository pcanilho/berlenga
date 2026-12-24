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

#include "modules/modules_enabled.gen.h" // For astcenc, bc7f.

#ifdef MODULE_ASTCENC_ENABLED
#include "modules/astcenc/image_compress_astcenc.h"
#endif

#ifdef MODULE_BC7F_ENABLED
#include "modules/bc7f/image_compress_bc7f.h"
#endif

// The key holds this version instead of the build's code fingerprint (WorldCacheKey::CODE_KEY_STAGE_VERSION), so the
// compressed scans survive rebuilds. Bump it when the compressor (modules/bc7f, modules/cvtt) or how this file calls
// it changes, so pieces of the old output are not read.
static constexpr uint32_t SCAN_BC7_VERSION = 2;
// The same for the normal maps' BC5 (modules/betsy's BC4 encoder, one block per channel).
static constexpr uint32_t SCAN_BC5_VERSION = 1;
// Devices without BC (phones): ASTC 4x4 for the rest (thirdparty/astcenc, medium preset; its
// quickest for baked pictures, which the key says) and EAC RG11 for the normal
// maps (thirdparty/etcpak).
static constexpr uint32_t SCAN_ASTC_VERSION = 1;
static constexpr uint32_t SCAN_EAC_VERSION = 1;
static constexpr uint32_t SCAN_BC1_VERSION = 1;
static constexpr uint32_t SCAN_ETC2_VERSION = 1;

static Mutex scan_stats_mutex;
static ScanTextureStats scan_stats;

ScanTextureStats scan_texture_get_stats() {
	MutexLock lock(scan_stats_mutex);
	return scan_stats;
}

void scan_texture_print_stats(const String &p_who) {
	const ScanTextureStats s = scan_texture_get_stats();
	print_line(vformat("%s: scans block compressed (BC7/BC5 or ASTC/EAC) %d compressed (%.1f s), %d from the world cache, %d uncompressed; %.0f MB as RGBA8 -> %.0f MB.",
			p_who, s.compressed, s.compress_seconds, s.cached, s.uncompressed, double(s.bytes_before) / 1048576.0, double(s.bytes_after) / 1048576.0));
}

namespace {

enum ScanCodec {
	SCAN_CODEC_NONE,
	SCAN_CODEC_BC7, // colour, roughness, height: desktop
	SCAN_CODEC_BC5, // normals: desktop
	SCAN_CODEC_ASTC, // colour, roughness, height: devices without BC
	SCAN_CODEC_EAC, // normals: devices without BC
	SCAN_CODEC_BC1, // one tint in shades: desktop
	SCAN_CODEC_ETC2, // one tint in shades: devices without BC
};

enum ScanKind {
	SCAN_KIND_COLOUR,
	SCAN_KIND_NORMAL,
	SCAN_KIND_TINT,
};

bool _rd_samples(RenderingDevice *p_rd, RD::DataFormat p_format) {
	return p_rd->texture_is_format_supported_for_usage(p_format, RD::TEXTURE_USAGE_SAMPLING_BIT);
}

// The block format a scan takes on this device: BC where the device samples it (every desktop GPU), else the formats
// phones sample (ASTC and ETC2/EAC: required by Android's Vulkan baseline and on every Apple GPU since A8), as each
// engine's mobile texture pipeline picks them (Unreal's Android ASTC and ETC2 cooks, Unity's per-platform overrides,
// Godot's own ETC2/ASTC imports). BERLENGA_SCANS_MOBILE_FORMATS=1 takes the phone formats on any device; one that
// cannot sample them gets them decompressed at upload (TextureStorage), so a cloud run still shows what they keep.
ScanCodec _scan_codec(ScanKind p_kind) {
	const bool normal = p_kind == SCAN_KIND_NORMAL;
	// A build without the small format's encoder keeps a tint as any colour.
	const bool tint_encoder = p_kind == SCAN_KIND_TINT && (Image::_image_compress_bc_func || Image::_image_compress_bc_rd_func);
	if (!bool(GLOBAL_GET("rendering/textures/scans/compress"))) {
		return SCAN_CODEC_NONE;
	}
	RenderingDevice *rd = RenderingDevice::get_singleton();
	// The Compatibility renderer keeps the scan as it is.
	if (rd == nullptr) {
		return SCAN_CODEC_NONE;
	}
	static const bool force_mobile = OS::get_singleton()->get_environment("BERLENGA_SCANS_MOBILE_FORMATS") == "1";
	if (!force_mobile) {
		if (tint_encoder && _rd_samples(rd, RD::DATA_FORMAT_BC1_RGB_UNORM_BLOCK) && _rd_samples(rd, RD::DATA_FORMAT_BC1_RGB_SRGB_BLOCK)) {
			return SCAN_CODEC_BC1;
		}
		if (normal && _rd_samples(rd, RD::DATA_FORMAT_BC5_UNORM_BLOCK)) {
			return SCAN_CODEC_BC5;
		}
		if (!normal && _rd_samples(rd, RD::DATA_FORMAT_BC7_UNORM_BLOCK) && _rd_samples(rd, RD::DATA_FORMAT_BC7_SRGB_BLOCK)) {
			return SCAN_CODEC_BC7;
		}
	}
	if (p_kind == SCAN_KIND_TINT && Image::_image_compress_etc2_func && (force_mobile || (_rd_samples(rd, RD::DATA_FORMAT_ETC2_R8G8B8_UNORM_BLOCK) && _rd_samples(rd, RD::DATA_FORMAT_ETC2_R8G8B8_SRGB_BLOCK)))) {
		return SCAN_CODEC_ETC2;
	}
	if (normal && (force_mobile || _rd_samples(rd, RD::DATA_FORMAT_EAC_R11G11_UNORM_BLOCK))) {
		return SCAN_CODEC_EAC;
	}
	if (!normal && (force_mobile || (_rd_samples(rd, RD::DATA_FORMAT_ASTC_4x4_UNORM_BLOCK) && _rd_samples(rd, RD::DATA_FORMAT_ASTC_4x4_SRGB_BLOCK)))) {
		return SCAN_CODEC_ASTC;
	}
	return SCAN_CODEC_NONE;
}

} // namespace

bool scan_texture_have_bc7() {
#ifdef MODULE_BC7F_ENABLED
	return true;
#else
	return Image::_image_compress_bptc_func != nullptr;
#endif
}

bool scan_image_compress_bc7(const Ref<Image> &r_image) {
#ifdef MODULE_BC7F_ENABLED
	return image_compress_bc7f(r_image.ptr()) == OK;
#else
	// Generic source: every channel kept as it is (detail encodings keep their three channels).
	return Image::_image_compress_bptc_func && r_image->compress(Image::COMPRESS_BPTC, Image::COMPRESS_SOURCE_GENERIC) == OK;
#endif
}

static Ref<ImageTexture> _scan_texture_create(const Ref<Image> &p_image, ScanKind p_kind, bool p_quick = false) {
	ERR_FAIL_COND_V(p_image.is_null() || p_image->is_empty(), Ref<ImageTexture>());
	const ScanCodec codec = p_image->is_compressed() ? SCAN_CODEC_NONE : _scan_codec(p_kind);
	if (codec == SCAN_CODEC_NONE) {
		MutexLock lock(scan_stats_mutex);
		scan_stats.uncompressed++;
		return ImageTexture::create_from_image(p_image);
	}
	Ref<Image> img = p_image;
	if (img->get_format() != Image::FORMAT_RGBA8 && img->get_format() != Image::FORMAT_RGB8) {
		// L8 and the like: the encoders take 8-bit colour (the shader reads the same channels, an L8 texel is grey in
		// each).
		img = img->duplicate();
		img->convert(Image::FORMAT_RGBA8);
	}
	const bool mipmaps = img->has_mipmaps();
	const int w = img->get_width();
	const int h = img->get_height();
	// The device stores RGB8 as RGBA8 (no 24-bit sampled format on desktop GPUs).
	const uint64_t before = Image::get_image_data_size(w, h, Image::FORMAT_RGBA8, mipmaps);
	Image::Format out_format = Image::FORMAT_MAX;
	const char *stage = "";
	uint32_t version = 0;
	switch (codec) {
		case SCAN_CODEC_BC7:
			out_format = Image::FORMAT_BPTC_RGBA;
			stage = "scan_bc7";
			version = SCAN_BC7_VERSION;
			break;
		case SCAN_CODEC_BC5:
			out_format = Image::FORMAT_RGTC_RG;
			stage = "scan_bc5";
			version = SCAN_BC5_VERSION;
			break;
		case SCAN_CODEC_ASTC:
			out_format = Image::FORMAT_ASTC_4x4;
			stage = "scan_astc";
			version = SCAN_ASTC_VERSION;
			break;
		case SCAN_CODEC_EAC:
			out_format = Image::FORMAT_ETC2_RG11;
			stage = "scan_eac";
			version = SCAN_EAC_VERSION;
			break;
		case SCAN_CODEC_BC1:
			out_format = Image::FORMAT_DXT1;
			stage = "scan_bc1";
			version = SCAN_BC1_VERSION;
			break;
		case SCAN_CODEC_ETC2:
			out_format = Image::FORMAT_ETC2_RGB8;
			stage = "scan_etc2";
			version = SCAN_ETC2_VERSION;
			break;
		case SCAN_CODEC_NONE:
			break;
	}
	// ASTC's 4x4 blocks need an edge that is a multiple of 4 (the encoder would resize): scans are powers of two.
	if (codec == SCAN_CODEC_ASTC && ((w % 4) != 0 || (h % 4) != 0)) {
		MutexLock lock(scan_stats_mutex);
		scan_stats.uncompressed++;
		return ImageTexture::create_from_image(p_image);
	}
	const int64_t after = Image::get_image_data_size(w, h, out_format, mipmaps);

	const bool cache = WorldCache::is_enabled();
	String name;
	if (cache) {
		WorldCacheKey key(stage, WorldCacheKey::CODE_KEY_STAGE_VERSION);
		key.value(version);
		key.value(int32_t(w));
		key.value(int32_t(h));
		key.value(int32_t(img->get_format()));
		key.value(uint8_t(mipmaps));
		if (codec == SCAN_CODEC_ASTC && p_quick) {
			key.value(uint8_t(1));
		}
		const Vector<uint8_t> src = img->get_data();
		key.bytes(src.ptr(), src.size());
		name = key.finish();
		Vector<uint8_t> data;
		if (WorldCache::load_any(stage, name, data) && data.size() == after) {
			{
				MutexLock lock(scan_stats_mutex);
				scan_stats.cached++;
				scan_stats.bytes_before += before;
				scan_stats.bytes_after += after;
			}
			return ImageTexture::create_from_image(Image::create_from_data(w, h, mipmaps, out_format, data));
		}
	}
	bool have_encoder = false;
	switch (codec) {
		case SCAN_CODEC_BC7:
			have_encoder = scan_texture_have_bc7();
			break;
		case SCAN_CODEC_BC5:
			have_encoder = Image::_image_compress_bc_rd_func != nullptr;
			break;
		case SCAN_CODEC_ASTC:
			have_encoder = Image::_image_compress_astc_func != nullptr;
			break;
		case SCAN_CODEC_EAC:
		case SCAN_CODEC_ETC2:
			have_encoder = Image::_image_compress_etc2_func != nullptr;
			break;
		case SCAN_CODEC_BC1:
			have_encoder = Image::_image_compress_bc_func != nullptr || Image::_image_compress_bc_rd_func != nullptr;
			break;
		case SCAN_CODEC_NONE:
			break;
	}
	if (!have_encoder) {
		// A build without the encoder (export templates without betsy_export_templates,
		// astcenc_export_templates or etcpak_export_templates) and no cached copy.
		MutexLock lock(scan_stats_mutex);
		scan_stats.uncompressed++;
		return ImageTexture::create_from_image(p_image);
	}
	const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	Ref<Image> c = img->duplicate();
	Error err = OK;
	switch (codec) {
		case SCAN_CODEC_BC5:
			// x and y in BC5's two BC4 blocks, z rebuilt by the readers. Only modules/betsy's encoder (on the GPU, the
			// BC4 search of Betsy): etcpak's, the CPU fallback of Image::compress, keeps 2 dB less of the ground normals
			// (docs/ideas/texture-memory.md), so without betsy the normals stay uncompressed instead.
			err = Image::_image_compress_bc_rd_func(c.ptr(), Image::USED_CHANNELS_RG);
			break;
		case SCAN_CODEC_BC7:
			err = scan_image_compress_bc7(c) ? OK : FAILED;
			break;
		case SCAN_CODEC_ASTC:
			// 4x4 (8 bits a texel, as BC7): on the ground scans within a dB of BC7, where 6x6 loses 5 to 6 dB more
			// (docs/ideas/texture-memory.md). Every channel kept, as BC7 keeps them.
#ifdef MODULE_ASTCENC_ENABLED
			err = image_compress_astc_4x4(c.ptr(), p_quick);
#else
			err = c->compress_from_channels(Image::COMPRESS_ASTC, Image::USED_CHANNELS_RGBA, Image::COMPRESS_PROFILE_MAX_QUALITY);
#endif
			break;
		case SCAN_CODEC_EAC:
			// x and y in EAC's two 11-bit channels (8 bits a texel, BC5's counterpart, z rebuilt by the readers as with
			// BC5): on the ground normals 1 to 2 dB over ASTC 4x4 in its two-channel (luminance-alpha) mode, without the
			// swizzle that mode needs, at a hundredth of its encoding time.
			err = c->compress_from_channels(Image::COMPRESS_ETC2, Image::USED_CHANNELS_RG);
			break;
		case SCAN_CODEC_BC1:
			// Shades of one tint lie on a line, which is what a BC1 block holds: etcpak's encoder on the CPU, under a
			// hundredth of BC7's time, or betsy's on the GPU in a build without it.
			if (Image::_image_compress_bc_func) {
				Image::_image_compress_bc_func(c.ptr(), Image::USED_CHANNELS_RGB);
			} else {
				err = Image::_image_compress_bc_rd_func(c.ptr(), Image::USED_CHANNELS_RGB);
			}
			break;
		case SCAN_CODEC_ETC2:
			// A block's base colour and steps of brightness: shades of one tint again.
			err = c->compress_from_channels(Image::COMPRESS_ETC2, Image::USED_CHANNELS_RGB);
			break;
		case SCAN_CODEC_NONE:
			break;
	}
	if (err != OK || c->get_format() != out_format) {
		MutexLock lock(scan_stats_mutex);
		scan_stats.uncompressed++;
		return ImageTexture::create_from_image(p_image);
	}
	const double secs = double(OS::get_singleton()->get_ticks_usec() - t0) / 1000000.0;
	if (cache) {
		const Vector<uint8_t> out = c->get_data();
		WorldCache::store(stage, name, out.ptr(), out.size());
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

String scan_texture_uncompressed_reason() {
	if (scan_texture_get_format() != Image::FORMAT_MAX) {
		return String();
	}
	if (!bool(GLOBAL_GET("rendering/textures/scans/compress"))) {
		return "rendering/textures/scans/compress is off";
	}
	if (RenderingDevice::get_singleton() == nullptr) {
		return "the Compatibility renderer keeps pictures as they are";
	}
	return _scan_codec(SCAN_KIND_COLOUR) == SCAN_CODEC_NONE ? "the device samples neither BC7 nor ASTC" : "this build has no encoder for the device's format";
}

Image::Format scan_texture_get_format() {
	switch (_scan_codec(SCAN_KIND_COLOUR)) {
		case SCAN_CODEC_BC7:
			return scan_texture_have_bc7() ? Image::FORMAT_BPTC_RGBA : Image::FORMAT_MAX;
		case SCAN_CODEC_ASTC:
			return Image::_image_compress_astc_func ? Image::FORMAT_ASTC_4x4 : Image::FORMAT_MAX;
		default:
			return Image::FORMAT_MAX;
	}
}

Ref<ImageTexture> scan_texture_create(const Ref<Image> &p_image) {
	return _scan_texture_create(p_image, SCAN_KIND_COLOUR);
}

Ref<ImageTexture> scan_texture_create_baked(const Ref<Image> &p_image) {
	return _scan_texture_create(p_image, SCAN_KIND_COLOUR, true);
}

Ref<ImageTexture> scan_texture_create_tint(const Ref<Image> &p_image) {
	return _scan_texture_create(p_image, SCAN_KIND_TINT);
}

Ref<ImageTexture> scan_texture_create_normal(const Ref<Image> &p_image) {
	return _scan_texture_create(p_image, SCAN_KIND_NORMAL);
}
