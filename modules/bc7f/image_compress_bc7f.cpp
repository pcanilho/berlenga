/**************************************************************************/
/*  image_compress_bc7f.cpp                                               */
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

#include "image_compress_bc7f.h"

#include "core/object/worker_thread_pool.h"

#include <bc7f.h>

namespace {

struct BC7FRow {
	const uint8_t *src = nullptr; // the mipmap's first texel
	uint8_t *dst = nullptr; // the row's first block
	int width = 0;
	int height = 0;
	int y = 0;
};

void encode_row(const BC7FRow &p_row) {
	uint8_t block[64];
	uint8_t *dst = p_row.dst;
	for (int x = 0; x < p_row.width; x += 4) {
		for (int j = 0; j < 4; j++) {
			// Past the edge, the last row and column repeat.
			const uint8_t *line = p_row.src + int64_t(MIN(p_row.y + j, p_row.height - 1)) * p_row.width * 4;
			for (int i = 0; i < 4; i++) {
				memcpy(block + (j * 4 + i) * 4, line + MIN(x + i, p_row.width - 1) * 4, 4);
			}
		}
		bc7f_encoder::encode_block(dst, block);
		dst += 16;
	}
}

void encode_rows(void *p_rows, uint32_t p_index) {
	encode_row(static_cast<const BC7FRow *>(p_rows)[p_index]);
}

} // namespace

Error image_compress_bc7f(Image *p_image) {
	ERR_FAIL_COND_V(p_image->is_empty() || p_image->is_compressed() || p_image->get_format() > Image::FORMAT_RGBA8, ERR_INVALID_PARAMETER);
	bc7f_encoder::init();
	if (p_image->get_format() != Image::FORMAT_RGBA8) {
		p_image->convert(Image::FORMAT_RGBA8);
	}
	const int width = p_image->get_width();
	const int height = p_image->get_height();
	const bool mipmaps = p_image->has_mipmaps();
	// A compressed image's edges are whole blocks; its smaller mipmaps follow from them. An image whose edges are not
	// is padded by Image::resize() first, as astcenc's module does.
	if ((width > 2 && width % 4 != 0) || (height > 2 && height % 4 != 0)) {
		p_image->resize(width > 2 ? (width + 3) & ~3 : width, height > 2 ? (height + 3) & ~3 : height);
		return image_compress_bc7f(p_image);
	}

	Vector<uint8_t> data;
	data.resize(Image::get_image_data_size(width, height, Image::FORMAT_BPTC_RGBA, mipmaps));
	uint8_t *dst = data.ptrw();
	const uint8_t *src = p_image->ptr();

	LocalVector<BC7FRow> rows;
	const int levels = mipmaps ? Image::get_image_required_mipmaps(width, height, Image::FORMAT_BPTC_RGBA) : 0;
	for (int level = 0; level <= levels; level++) {
		BC7FRow row;
		row.src = src + Image::get_image_mipmap_offset_and_dimensions(width, height, Image::FORMAT_RGBA8, level, row.width, row.height);
		row.dst = dst + Image::get_image_mipmap_offset(width, height, Image::FORMAT_BPTC_RGBA, level);
		for (row.y = 0; row.y < row.height; row.y += 4) {
			rows.push_back(row);
			row.dst += int64_t((row.width + 3) / 4) * 16;
		}
	}

	WorkerThreadPool *pool = WorkerThreadPool::get_singleton();
	const WorkerThreadPool::GroupID group = pool->add_native_group_task(&encode_rows, rows.ptr(), rows.size(), -1, true, SNAME("BC7F Compress"));
	pool->wait_for_group_task_completion(group);

	p_image->set_data(width, height, mipmaps, Image::FORMAT_BPTC_RGBA, data);
	return OK;
}
