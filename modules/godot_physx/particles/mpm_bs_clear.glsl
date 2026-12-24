#[compute]
#version 450

#include "mpm_block_inc.glsl"

layout(local_size_x = GROUP) in;

// Reset the block hash table and the active-block counter. The node pool is
// cleared per-block by mpm_bs_clearnodes (indirect) once the count is known.
void main() {
	uint i = gl_GlobalInvocationID.x;
	if (i < HASHN) {
		BHASH(i) = HASH_EMPTY;
		BHASH_VAL(i) = HASH_EMPTY;
	}
	if (i == 0u) {
		BCOUNT = 0u;
	}
}
