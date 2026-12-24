/**************************************************************************/
/*  scan_texture_bc7.h                                                    */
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

#include "core/io/image.h"
#include "scene/resources/image_texture.h"

// Scanned textures that systems load from files at run time (ground layers and overlays, stones, cave walls, bark and
// wood detail; no import step) are block compressed the way an import compresses them: BC7 (BPTC), 1 byte a texel
// against the 4 of the uncompressed RGBA8 the device keeps for an RGB8 image. The established practice of every
// engine's texture pipeline (Unreal TC_Default/TC_Normalmap, Unity, Godot's own VRAM compression; Microsoft's BC7
// format spec), run at load time with the result kept in the world cache (Unreal's derived data cache, by content
// hash), so only the first launch after a scan changes pays the compression. docs/ideas/texture-memory.md.
//
// Not for tangent-space normal maps: on the ground scans BC7 keeps only 30-42 dB of them (noisy grass and soil normals),
// against 40-74 dB for colour, roughness and height. They take scan_texture_create_normal.
//
// Devices that cannot sample BC (phones) take ASTC 4x4 instead, also 1 byte a texel (ARM's astcenc, the encoder of
// Godot's own ASTC import); see scan_texture_bc7.cpp, _scan_codec().
//
// p_image: the scan, mipmapped, uncompressed. Kept uncompressed when rendering/textures/scans/compress is off, when
// the device samples neither BC7 nor ASTC, or when the build has no encoder for its format and the world cache has no
// copy.
Ref<ImageTexture> scan_texture_create(const Ref<Image> &p_image);

// The same for pictures the engine bakes itself on the first launch, by the hundred (plants' leaves and far stand-ins):
// ASTC with its encoder's quickest search, about four times faster for 0.5 to 1.5 dB. BC7 is the same either way.
Ref<ImageTexture> scan_texture_create_baked(const Ref<Image> &p_image);

// A tangent-space normal map as BC5 (x and y, 1 byte a texel; Unreal's TC_Normalmap, Godot's own normal-map import):
// 33-49 dB of x and y on the ground scans, 2-5 dB over BC7. The blue channel reads 0, so every reader of these maps uses
// only .xy (all do: the terrain layers' hex tiling, the mud, sand, beach and snow globals, the cliff, stone and cave
// walls, and the path tracer's ground scans). Devices without BC take EAC RG11, BC5's counterpart (two 11-bit
// channels, 1 byte a texel, blue 0 as well). Uncompressed under the same conditions as above, and when the build has
// no betsy (GPU) encoder for BC5 or no etcpak encoder for EAC.
Ref<ImageTexture> scan_texture_create_normal(const Ref<Image> &p_image);

// Opaque shades of one tint (the light a leaf lets through): BC1, or ETC2 RGB on devices without BC, half a byte a texel,
// encoded in a hundredth of BC7's or ASTC's time. Not for a map with several hues in a block, which these formats blend.
Ref<ImageTexture> scan_texture_create_tint(const Ref<Image> &p_image);

// The BC7 half of scan_texture_create() for a caller that keeps the image itself: the 8-bit image and its mipmaps to BC7
// in place, by the quick run-time encoder where this build has it, else the importer's. False, the image untouched,
// without either (scan_texture_have_bc7() says so beforehand).
bool scan_texture_have_bc7();
bool scan_image_compress_bc7(const Ref<Image> &r_image);

// The format scan_texture_create() gives colour here (Image::Format), FORMAT_MAX where it leaves images as they are: for
// the key of a cached piece that holds such textures.
Image::Format scan_texture_get_format();

// Counters for the log: scans compressed now, scans read from the cache, scans left uncompressed, seconds compressing.
struct ScanTextureStats {
	uint32_t compressed = 0;
	uint32_t cached = 0;
	uint32_t uncompressed = 0;
	double compress_seconds = 0.0;
	uint64_t bytes_before = 0;
	uint64_t bytes_after = 0;
};
ScanTextureStats scan_texture_get_stats();
// Why colour scans stay uncompressed here, for a log; empty when they do not.
String scan_texture_uncompressed_reason();
// One log line of the totals so far, prefixed by p_who.
void scan_texture_print_stats(const String &p_who);
