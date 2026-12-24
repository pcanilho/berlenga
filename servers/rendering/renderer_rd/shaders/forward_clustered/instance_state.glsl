#[compute]

#version 450

#VERSION_DEFINES

#ifdef INSTANCE_STATE_BATCHED
// One dispatch per material: every MultiMesh's records and states reached by device address (Vulkanised 2026, "GPU
// driven rendering": a job table, each workgroup finding its job by a search over the job's first workgroup).
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_buffer_reference_uvec2 : require
#endif

// Instance state (docs/ideas/gpu-driven-plants.md): a spatial material's instance_state() run once per MultiMesh record
// per frame, for this frame and for the previous one, so every pass's vertex() reads it instead of working it out per
// vertex (INSTANCE_STATE_0 to INSTANCE_STATE_3, scene_forward_clustered.glsl).

layout(local_size_x = 64, local_size_y = 1, local_size_z = 1) in;

/* SET 0: GLOBAL DATA */

#include "../samplers_inc.glsl"

layout(set = 0, binding = 2, std430) restrict readonly buffer GlobalShaderUniformData {
	vec4 data[];
}
global_shader_uniforms;

/* SET 1: THE MULTIMESH (one dispatch each), or by address (INSTANCE_STATE_BATCHED: set 1 unused) */

#ifdef INSTANCE_STATE_BATCHED

layout(buffer_reference, std430, buffer_reference_align = 16) readonly buffer RecordsRef {
	vec4 data[];
};

layout(buffer_reference, std430, buffer_reference_align = 16) buffer StatesRef {
	vec4 data[];
};

RecordsRef records;
StatesRef states;

#else

layout(set = 1, binding = 0, std430) restrict readonly buffer Records {
	vec4 data[];
}
records;

// data[0]: vec4s per record, records, previous half's time, current half's time; then the current half, the previous
// (where a motion pass reads it), the CULL flags.
layout(set = 1, binding = 1, std430) restrict buffer States {
	vec4 data[];
}
states;

#endif

/* SET 2: THIS FRAME */

struct DispatchParams {
	vec4 model[3]; // The drawing instance's transform, rows of a 3x4 (as InstanceData.transform).
	vec4 prev_model[3];
	uint count;
	uint stride; // vec4s per record
	uint color_offset; // vec4 within the record, 0xFFFFFFFF: none
	uint custom_offset;
	uint current_base; // vec4 where this frame's records start (motion vector halves)
	uint previous_base;
	uint per; // state vec4s per record
	uint format_2d;
	uvec2 records_address; // INSTANCE_STATE_BATCHED only
	uvec2 states_address;
	uint first_group; // The job's first workgroup within its batch.
	uint cull_offset; // vec4 where the CULL flags start in the states
	uint previous; // 1: the previous frame's half is written too (a motion pass reads it)
	uint pad0;
};

layout(set = 2, binding = 0, std430) restrict readonly buffer Dispatches {
	DispatchParams data[];
}
dispatches;

layout(set = 2, binding = 1, std140) uniform FrameData {
	mat4 main_cam;
	mat4 prev_main_cam;
	float time;
	float prev_time;
	float pad0;
	float pad1;
}
frame;

layout(push_constant, std430) uniform Params {
	uint dispatch; // The job, or the batch's first job (INSTANCE_STATE_BATCHED).
	uint dispatch_count; // INSTANCE_STATE_BATCHED: jobs in the batch.
	uint group_base; // INSTANCE_STATE_BATCHED: workgroups before this dispatch (batches past the group count limit).
	uint pad2;
}
params;

/* SET 3: MATERIAL */

#ifdef MATERIAL_UNIFORMS_USED
/* clang-format off */
layout(set = 3, binding = 0, std140) uniform MaterialUniforms {
#MATERIAL_UNIFORMS
} material;
/* clang-format on */
#endif

// What instance_state() reads, set before each of its two runs.
uint state_dispatch;
float state_time;
bool state_previous;
uint state_index;
mat4 state_model;
mat4 state_main_cam;
vec4 state_custom;
vec4 state_color;
vec4 state_out[4];
bool state_cull;

#GLOBALS

mat4 state_record_model(uint p_base, DispatchParams p) {
	uint ofs = p_base + state_index * p.stride;
	mat4 m;
	if (p.format_2d != 0u) {
		m = mat4(records.data[ofs + 0u], records.data[ofs + 1u], vec4(0.0, 0.0, 1.0, 0.0), vec4(0.0, 0.0, 0.0, 1.0));
	} else {
		m = mat4(records.data[ofs + 0u], records.data[ofs + 1u], records.data[ofs + 2u], vec4(0.0, 0.0, 0.0, 1.0));
	}
	return transpose(m);
}

void state_run(uint p_base, mat4 p_node) {
	DispatchParams p = dispatches.data[state_dispatch];
	uint ofs = p_base + state_index * p.stride;
	state_model = p_node * state_record_model(p_base, p);
	state_custom = p.custom_offset != 0xFFFFFFFFu ? records.data[ofs + p.custom_offset] : vec4(0.0);
	state_color = p.color_offset != 0xFFFFFFFFu ? records.data[ofs + p.color_offset] : vec4(1.0);
	state_out[0] = vec4(0.0);
	state_out[1] = vec4(0.0);
	state_out[2] = vec4(0.0);
	state_out[3] = vec4(0.0);
	state_cull = false;
	{
#CODE : INSTANCE_STATE
	}
}

void main() {
#ifdef INSTANCE_STATE_BATCHED
	// The last job whose first workgroup is at or before this one (the same for the whole workgroup).
	uint group = params.group_base + gl_WorkGroupID.x;
	uint lo = params.dispatch;
	uint hi = params.dispatch + params.dispatch_count - 1u;
	while (lo < hi) {
		uint mid = (lo + hi + 1u) >> 1u;
		if (dispatches.data[mid].first_group <= group) {
			lo = mid;
		} else {
			hi = mid - 1u;
		}
	}
	state_dispatch = lo;
	DispatchParams p = dispatches.data[lo];
	records = RecordsRef(p.records_address);
	states = StatesRef(p.states_address);
	uint index = (group - p.first_group) * 64u + gl_LocalInvocationID.x;
#else
	state_dispatch = params.dispatch;
	DispatchParams p = dispatches.data[params.dispatch];
	uint index = gl_GlobalInvocationID.x;
#endif
	if (index == 0u) {
		states.data[0] = vec4(float(p.per), float(p.count), frame.prev_time, frame.time);
	}
	if (index >= p.count) {
		return;
	}
	state_index = index;

	// This frame.
	state_time = frame.time;
	state_previous = false;
	state_main_cam = frame.main_cam;
	state_run(p.current_base, transpose(mat4(p.model[0], p.model[1], p.model[2], vec4(0.0, 0.0, 0.0, 1.0))));
	uint out_base = 1u + index * p.per;
	for (uint k = 0u; k < p.per; k++) {
		states.data[out_base + k] = state_out[k];
	}
	// CULL, one float per record after the halves (read by multimesh_cull.glsl).
	states.data[p.cull_offset + index / 4u][index % 4u] = state_cull ? 1.0 : 0.0;

	if (p.previous == 0u) {
		return;
	}

	// The previous frame, for the motion pass's previous vertex() call.
	state_time = frame.prev_time;
	state_previous = true;
	state_main_cam = frame.prev_main_cam;
	state_run(p.previous_base, transpose(mat4(p.prev_model[0], p.prev_model[1], p.prev_model[2], vec4(0.0, 0.0, 0.0, 1.0))));
	out_base = 1u + p.count * p.per + index * p.per;
	for (uint k = 0u; k < p.per; k++) {
		states.data[out_base + k] = state_out[k];
	}
}
