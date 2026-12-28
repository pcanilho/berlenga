#[compute]

#version 450

#VERSION_DEFINES

#extension GL_EXT_samplerless_texture_functions : require

layout(local_size_x = 64, local_size_y = 1, local_size_z = 1) in;

// The densest smoke texel of each block of the simulated gas the path tracer renders (raytracing_volume_inc.glsl), for
// its rays to step by: a majorant a block instead of one for the whole grid (docs/ideas/pt-gas-steps.md). One
// workgroup a block, over its cells and the border texel round them that trilinear reads near its sides blend in. Runs
// only in frames whose gas has moved on.

layout(set = 0, binding = 0) uniform texture3D density; // a: smoke
layout(set = 0, binding = 1, std430) restrict readonly buffer Table {
	uint table[];
};
// RTVolumeParams (400 bytes), then the maxima.
layout(set = 0, binding = 2, std430) restrict buffer Params {
	uvec4 level[10]; // NvFlowSparseLevelParams of the density level
	uint unused[60];
	float block_max[];
};

shared uint group_max; // the bits of a float >= 0, whose order as an integer is the float's

void main() {
	uint b = gl_WorkGroupID.x;
	if (gl_LocalInvocationIndex == 0u) {
		group_max = 0u;
	}
	memoryBarrierShared();
	barrier();
	uint v = table[b + level[4].z];
	if (b < level[1].w && (v >> 31u) != 0u) {
		// The block's first texel in the atlas is its border's (rt_volume_block_offset(), less one).
		ivec3 base = ivec3(int((v << 1u) | 1u) & 0xFFF, int((v >> 10u) | 1u) & 0x7FF, int((v >> 20u) | 1u) & 0x7FF) - 1;
		uvec3 dim = level[0].xyz + 3u;
		uint count = dim.x * dim.y * dim.z;
		float m = 0.0;
		for (uint i = gl_LocalInvocationIndex; i < count; i += gl_WorkGroupSize.x) {
			m = max(m, texelFetch(density, base + ivec3(i % dim.x, (i / dim.x) % dim.y, i / (dim.x * dim.y)), 0).a);
		}
		atomicMax(group_max, floatBitsToUint(m));
	}
	memoryBarrierShared();
	barrier();
	if (gl_LocalInvocationIndex == 0u) {
		block_max[b] = uintBitsToFloat(group_max);
	}
}
