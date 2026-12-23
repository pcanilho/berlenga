/**************************************************************************/
/*  bindless_block.cpp                                                    */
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

#include "bindless_block.h"

#include "servers/rendering/renderer_rd/storage_rd/texture_storage.h"

LocalVector<BindlessBlock *> BindlessBlock::live_blocks;
LocalVector<Pair<BindlessBlock::ReplaceListener, void *>> BindlessBlock::replace_listeners;

void BindlessBlock::texture_replaced(RID p_old, RID p_new) {
	for (BindlessBlock *block : live_blocks) {
		block->_texture_replaced(p_old, p_new);
	}
	for (const Pair<ReplaceListener, void *> &listener : replace_listeners) {
		listener.first(listener.second, p_old, p_new);
	}
}

void BindlessBlock::add_replace_listener(ReplaceListener p_listener, void *p_userdata) {
	replace_listeners.push_back(Pair<ReplaceListener, void *>(p_listener, p_userdata));
}

void BindlessBlock::remove_replace_listener(ReplaceListener p_listener, void *p_userdata) {
	for (uint32_t i = 0; i < replace_listeners.size(); i++) {
		if (replace_listeners[i].first == p_listener && replace_listeners[i].second == p_userdata) {
			replace_listeners.remove_at(i);
			return;
		}
	}
}

void BindlessBlock::_texture_replaced(RID p_old, RID p_new) {
	if (!is_initialized() || p_old == default_texture) {
		return;
	}
	HashMap<RID, uint32_t>::Iterator it = texture_to_index.find(p_old);
	if (it == texture_to_index.end()) {
		return;
	}
	const uint32_t index = it->value;
	texture_to_index.remove(it);
	// Release the sets that list the old texture rather than have RenderingDevice rebuild every one of them per
	// swap: streaming swaps many textures a frame and each set lists the whole table. Indices do not change, so
	// the version stays and materials keep their packing; the sets are rebuilt once, at the next finalize (and
	// by consumers, who see theirs invalid).
	if (uniform_set.is_valid() && rd->uniform_set_is_valid(uniform_set)) {
		rd->free_rid(uniform_set);
		uniform_set = RID();
		needs_refinalize = true;
		released_for_swap = true;
	}
	for (const RID &set : consumer_sets) {
		if (rd->uniform_set_is_valid(set)) {
			rd->free_rid(set);
		}
	}
	consumer_sets.clear();
	if (texture_to_index.has(p_new)) {
		// Already in the block elsewhere: this slot reads it too until it is reused.
		textures[index] = p_new;
		return;
	}
	textures[index] = p_new;
	texture_to_index[p_new] = index;
}

void BindlessBlock::initialize(RenderingDevice *p_rd) {
	ERR_FAIL_NULL(p_rd);

	rd = p_rd;
	if (live_blocks.find(this) < 0) {
		live_blocks.push_back(this);
	}

	default_texture = RendererRD::TextureStorage::get_singleton()->texture_rd_get_default(
			RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_WHITE);
	textures.push_back(default_texture);
	texture_to_index[default_texture] = 0;
}

// Slots whose texture went away (freed, not swapped) read the default from now on, and go to the free list.
bool BindlessBlock::_scrub_dead_textures() {
	bool scrubbed = false;
	for (uint32_t i = 1; i < textures.size(); i++) {
		if (textures[i] != default_texture && !rd->texture_is_valid(textures[i])) {
			HashMap<RID, uint32_t>::Iterator it = texture_to_index.find(textures[i]);
			if (it != texture_to_index.end() && it->value == i) {
				texture_to_index.remove(it);
			}
			textures[i] = default_texture;
			if (free_indices_count < free_indices.size()) {
				free_indices[free_indices_count] = i;
			} else {
				free_indices.push_back(i);
			}
			++free_indices_count;
			scrubbed = true;
		}
	}
	if (scrubbed) {
		version++;
	}
	return scrubbed;
}

void BindlessBlock::begin_frame() {
	if (!is_initialized()) {
		return;
	}

	bool set_valid = uniform_set.is_valid() && rd->uniform_set_is_valid(uniform_set);
	if (set_valid) {
		return;
	}
	if (released_for_swap) {
		// A swap released the set on purpose and its slots stay where they are, but a texture may have gone away
		// since (freed, not swapped): with no set listing it, nothing tells the block, and the next set would list
		// a dead RID, fail, and fail again every frame (the path tracer and its materials never got a texture table).
		// Those slots alone read the default from now on.
		_scrub_dead_textures();
		return;
	}

	// Uniform set was externally invalidated (a texture was destroyed/recreated).
	// Scrub dead RIDs: replace with default and add slots to the freelist.
	uniform_set = RID();

	texture_to_index.clear();
	texture_to_index[default_texture] = 0;

	for (uint32_t i = 1; i < textures.size(); i++) {
		if (!rd->texture_is_valid(textures[i])) {
			textures[i] = default_texture;
			if (free_indices_count < free_indices.size()) {
				free_indices[free_indices_count] = i;
			} else {
				free_indices.push_back(i);
			}
			++free_indices_count;
		} else {
			texture_to_index[textures[i]] = i;
		}
	}

	needs_refinalize = true;
	version++;
}

uint32_t BindlessBlock::add_texture(RID p_texture) {
	ERR_FAIL_COND_V_MSG(!is_initialized(), 0, "BindlessBlock not initialized. Call initialize() first.");

	// Substitute null/stale RIDs with the default white texture.
	if (!p_texture.is_valid() || !rd->texture_is_valid(p_texture)) {
		p_texture = default_texture;
	}
	// The block is an array of 2D textures: one 3D, cube or layered texture in it fails the
	// whole set, and with it every traced frame. Such a texture reads as the default.
	if (p_texture != default_texture && rd->texture_get_format(p_texture).texture_type != RD::TEXTURE_TYPE_2D) {
		WARN_PRINT_ONCE("BindlessBlock: a material samples a texture that is not 2D (a 3D, cube or layered texture); the path tracer reads it as white.");
		p_texture = default_texture;
	}

	HashMap<RID, uint32_t>::Iterator it = texture_to_index.find(p_texture);
	if (it != texture_to_index.end()) {
		return it->value;
	}

	if (textures.size() >= MAX_BINDLESS_TEXTURES && free_indices_count == 0) {
		ERR_PRINT_ONCE("BindlessBlock: Maximum texture count exceeded. Using default texture.");
		return 0;
	}

	if (is_finalized()) {
		needs_refinalize = true;
	}

	uint32_t index;
	if (free_indices_count > 0) {
		--free_indices_count;
		index = free_indices[free_indices_count];
		textures[index] = p_texture;
	} else {
		index = textures.size();
		textures.push_back(p_texture);
	}

	texture_to_index[p_texture] = index;
	version++;
	return index;
}

RID BindlessBlock::create_uniform_set(RID p_shader, uint32_t p_set_index) const {
	ERR_FAIL_COND_V_MSG(!is_initialized(), RID(), "BindlessBlock not initialized.");

	Vector<RD::Uniform> uniforms;

	RD::Uniform u;
	u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
	u.binding = 0;
	u.variable_count = true;
	// A texture freed and not yet scrubbed (begin_frame(), finalize()) lists as the default: one dead RID would fail
	// the whole set.
	for (uint32_t i = 0; i < textures.size(); i++) {
		u.append_id(rd->texture_is_valid(textures[i]) ? textures[i] : default_texture);
	}
	uniforms.push_back(u);

	RID set = rd->uniform_set_create(uniforms, p_shader, p_set_index);
	if (set.is_valid()) {
		// Forget sets their consumers have freed meanwhile.
		for (int64_t i = int64_t(consumer_sets.size()) - 1; i >= 0; i--) {
			if (!rd->uniform_set_is_valid(consumer_sets[i])) {
				consumer_sets.remove_at_unordered(i);
			}
		}
		consumer_sets.push_back(set);
	}
	return set;
}

void BindlessBlock::finalize(RID p_shader, uint32_t p_set_index) {
	ERR_FAIL_COND_MSG(!is_initialized(), "BindlessBlock not initialized.");
	ERR_FAIL_COND_MSG(textures.is_empty(), "BindlessBlock has no textures.");

	if (is_finalized() && !needs_refinalize && rd->uniform_set_is_valid(uniform_set)) {
		return;
	}

	if (uniform_set.is_valid() && rd->uniform_set_is_valid(uniform_set)) {
		rd->free_rid(uniform_set);
	}
	// A texture freed since this frame began (after begin_frame()) would fail the set: those slots go first.
	_scrub_dead_textures();
	uniform_set = create_uniform_set(p_shader, p_set_index);
	ERR_FAIL_COND_MSG(!uniform_set.is_valid(), "Failed to create bindless uniform set.");
	rd->set_resource_name(uniform_set, "Bindless Texture Set");

	needs_refinalize = false;
	released_for_swap = false;
}

void BindlessBlock::clear() {
	if (uniform_set.is_valid() && rd && rd->uniform_set_is_valid(uniform_set)) {
		rd->free_rid(uniform_set);
	}
	uniform_set = RID();
	consumer_sets.clear(); // Owned and freed by their consumers.
	released_for_swap = false;
	textures.clear();
	texture_to_index.clear();
	free_indices.clear();
	free_indices_count = 0;
	rd = nullptr;
}

BindlessBlock::~BindlessBlock() {
	clear();
	live_blocks.erase(this);
}
