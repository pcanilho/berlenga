#!/bin/sh
# This file is part of Berlenga. SPDX-License-Identifier: MPL-2.0
# Compile a path tracing pipeline's shaders for an AMD RDNA3 GPU without the GPU (Mesa RADV null device,
# RADV_FORCE_FAMILY) and print each stage's registers, spills, scratch, instruction count and each group's stack
# size. Relative figures between builds or settings: register pressure on NVIDIA differs, the direction does not.
#
# 1. Dump the SPIR-V the engine hands the driver (lavapipe):
#      MESA_SPIRV_DUMP_PATH=/tmp/spv/NAME godot --path docs/bench/shadow_rays -- --scene=forest --custom --frames=3
# 2. Build this tool once:
#      gcc -O1 -o /tmp/rt_shader_stats tools/rt_shader_stats/rt_shader_stats.c thirdparty/spirv-reflect/spirv_reflect.c \
#          -Ithirdparty/vulkan/include -Ithirdparty/spirv-reflect -Ithirdparty/spirv-headers/include/spirv/unified1 -ldl
# 3. Run it on one pipeline's modules (the dump numbers them in creation order: chit, ahit, [call], rgen, miss):
#      tools/rt_shader_stats/run.sh /tmp/spv/NAME rgen spirv-249.spirv miss spirv-250.spirv \
#          hit spirv-246.spirv spirv-247.spirv call spirv-248.spirv
# A graphics pipeline, with specialization constants as the engine sets them (constant_id 1 is
# ShaderSpecialization::packed_1; bit 0 = MultiMesh):
#      SPEC="1=1" tools/rt_shader_stats/run.sh /tmp/spv/NAME vert spirv-250.spirv [frag spirv-251.spirv]
# Needs Mesa's RADV (mesa-vulkan-drivers) and XDG_RUNTIME_DIR set.
dir="$1"
shift
cd "$dir" || exit 1
VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/radeon_icd.json RADV_FORCE_FAMILY="${RADV_FORCE_FAMILY:-navi31}" \
	RADV_DEBUG=shaderstats,nocache "${RT_SHADER_STATS:-/tmp/rt_shader_stats}" "$@"
