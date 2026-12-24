// The BC7 encoder "bc7f" of Basis Universal, on its own. See extract.py and thirdparty/README.md.
// Copyright (C) 2019-2026 Binomial LLC. All Rights Reserved. SPDX-License-Identifier: Apache-2.0
#pragma once

#include <stdint.h>

namespace bc7f_encoder {

// Once, before the first encode; safe to call from several threads and again.
void init();

// One 4x4 block: 16 RGBA8 texels to 16 bytes of BC7. Tries every mode family and keeps the one with the least measured
// error ("non analytical"). A block that is opaque decodes to an alpha of exactly 255.
void encode_block(uint8_t *r_block, const uint8_t *p_rgba);

} // namespace bc7f_encoder
