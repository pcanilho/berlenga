// Ray cone footprints of custom shader texture() calls (after NVIDIA-RTX/godot nvidia-pt-dlss-dev 964ff0ecba).
// With rendering/pathtracing/custom_shader_texture_lod, ShaderCompiler emits each texture() as textureGrad() with
// the mesh UV (or UV2) footprint below, scaled by the call's coordinate math (UV * scale, fract(), uniform affine
// steps). The closest hit sets them from the hit's ray cone (rt_texture_cone()); zero reads the base level, as any-hit
// and callable stages do.
vec2 rt_uv_ddx = vec2(0.0);
vec2 rt_uv_ddy = vec2(0.0);
vec2 rt_uv2_ddx = vec2(0.0);
vec2 rt_uv2_ddy = vec2(0.0);

// ShaderCompiler's texture_debug_macro: records the Texture Mip debug view, in the closest hit only.
#ifdef RT_TEXTURE_MIP_RECORD
#define RT_TEXTURE_DEBUG(p_sampler, p_ddx, p_ddy, p_rank, p_aniso) rt_debug_record_texture(textureSize(p_sampler, 0), textureQueryLevels(p_sampler), p_ddx, p_ddy, p_rank, p_aniso),
#else
#define RT_TEXTURE_DEBUG(p_sampler, p_ddx, p_ddy, p_rank, p_aniso)
#endif
