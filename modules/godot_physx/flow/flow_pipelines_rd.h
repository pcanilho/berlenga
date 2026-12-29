// Berlenga. Mozilla Public License 2.0 (see COPYRIGHT.txt).

#pragma once

// The compute pipelines of PhysXFlow3D's gas: NVIDIA Flow's, which come as SPIR-V, and our own drawing passes, which come as
// GLSL. Each is made once a process, by the hash of its code, and kept until the engine closes, so a second grid, or one made
// again after PhysXFlow3D.idle_release, starts without them. request() makes them all on worker threads ahead of the first gas.

#include "core/string/ustring.h"
#include "core/templates/local_vector.h"
#include "core/templates/rid.h"
#include "core/templates/vector.h"

class RenderingDevice;

namespace FlowPipelinesRD {

struct Made {
	RID shader;
	RID pipeline;
};

// One of our own passes: compute, or a vertex and fragment stage, whose pipeline waits for its framebuffer.
struct Pass {
	String source; // GLSL with #[compute], or #[vertex] and #[fragment]
	String name; // for errors
	bool compute = true;
};

// From the table, or made now. Any thread; two that ask for the same one make it once. False where it can't be made.
bool from_spirv(RenderingDevice *p_rd, const Vector<uint8_t> &p_spirv, const String &p_name, Made &r_made);
bool from_glsl(RenderingDevice *p_rd, const Pass &p_pass, Made &r_made);
// Outside the table: the caller frees both.
Made make_own(RenderingDevice *p_rd, const Vector<uint8_t> &p_spirv);
// The table belongs to one device: the first that asked.
bool is_shared(const RenderingDevice *p_rd);

// Main thread. Starts making every pipeline the gas needs, once a run, and counts as a pipeline compilation in
// RenderingServer.get_rendering_not_ready_reasons() until they are done. Nothing to do without Flow or a device for it, with
// physics/physx_3d/flow/background_pipelines off, or while a movie is written: the first step makes them then.
void request();
// No request() is at work: a grid may start.
bool is_ready();

// Render thread, once no grid is left: when the engine closes.
void free_all();
// Since the start: pipelines put into the table, taken from it, and those of the first that were made while a frame waited.
void get_counts(int &r_built, int &r_reused, int &r_late);

} // namespace FlowPipelinesRD
