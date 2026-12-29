// Berlenga. Mozilla Public License 2.0 (see COPYRIGHT.txt).

#include "flow_pipelines_rd.h"

#include "flow_backend.h"
#include "flow_context_rd.h"
#include "flow_scatter_rd.h"
#include "flow_shimmer_rd.h"
#include "physx_flow_render_effect.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/object/callable_mp.h"
#include "core/object/worker_thread_pool.h"
#include "core/os/condition_variable.h"
#include "core/os/mutex.h"
#include "core/os/os.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/hashfuncs.h"
#include "core/version.h"
#include "servers/rendering/renderer_rd/pipeline_hash_map_rd.h"
#include "servers/rendering/renderer_rd/shader_rd.h"
#include "servers/rendering/rendering_device_binds.h"
#include "servers/rendering/rendering_server.h"
#include "servers/rendering/rendering_shader_container.h"

#include <atomic>

namespace FlowPipelinesRD {

namespace {

BinaryMutex table_mutex;
ConditionVariable table_changed;
HashMap<uint64_t, Made> table;
HashSet<uint64_t> in_work; // being made by a thread
std::atomic<RenderingDevice *> table_rd = nullptr;
std::atomic<int> built = 0;
std::atomic<int> reused = 0;
std::atomic<int> late = 0;
std::atomic<bool> at_work = false; // request()'s

uint64_t hash_bytes(const uint8_t *p_bytes, int p_size) {
	return ((uint64_t)hash_murmur3_buffer(p_bytes, p_size, 0x464c4f57) << 32) | hash_murmur3_buffer(p_bytes, p_size, 0x524e4456);
}

// Turning SPIR-V into a RenderingDevice shader (reflection, and on D3D12 the conversion to DXIL) costs ~15 s for Flow's 120
// shaders on every launch, so the compiled result is kept in Godot's own shader cache folder (the editor's
// .godot/shader_cache, user://shader_cache in a running game; none when the project disables shader caching) -- per graphics
// API and engine build, keyed by the code's hash. Per engine version and shader container format, not per build: builds with
// another container format (a branch that bumped it) keep their own folder, so alternating between them doesn't reject and
// rewrite each other's binaries on every launch.
String cache_path(RenderingDevice *p_rd, uint64_t p_key, String &r_dir) {
	const String &cache_root = ShaderRD::get_shader_cache_user_dir();
	r_dir = cache_root.is_empty() ? String() : cache_root.path_join("physx_flow").path_join(vformat("%s_%s_c%d", p_rd->get_device_api_name().validate_filename().to_lower(), String(VERSION_NUMBER), RenderingShaderContainer::CONTAINER_VERSION));
	return r_dir.is_empty() ? String() : r_dir.path_join(vformat("%016x.cache", p_key));
}

RID shader_from_cache(RenderingDevice *p_rd, const String &p_path) {
	if (p_path.is_empty() || !FileAccess::exists(p_path)) {
		return RID();
	}
	const Vector<uint8_t> binary = FileAccess::get_file_as_bytes(p_path);
	return binary.is_empty() ? RID() : p_rd->shader_create_from_bytecode(binary);
}

RID shader_from_stages(RenderingDevice *p_rd, const Vector<RD::ShaderStageSPIRVData> &p_stages, const String &p_name, const String &p_dir, const String &p_path) {
	const Vector<uint8_t> binary = p_rd->shader_compile_binary_from_spirv(p_stages, p_name);
	if (binary.is_empty()) {
		return RID();
	}
	if (!p_dir.is_empty() && DirAccess::make_dir_recursive_absolute(p_dir) == OK) {
		Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::WRITE);
		if (f.is_valid()) {
			f->store_buffer(binary.ptr(), binary.size());
		}
	}
	return p_rd->shader_create_from_bytecode(binary);
}

RID shader_from_spirv(RenderingDevice *p_rd, const Vector<uint8_t> &p_spirv, uint64_t p_key) {
	String dir;
	const String path = cache_path(p_rd, p_key, dir);
	const RID cached = shader_from_cache(p_rd, path);
	if (cached.is_valid()) {
		return cached;
	}
	RD::ShaderStageSPIRVData stage;
	stage.shader_stage = RD::SHADER_STAGE_COMPUTE;
	stage.spirv = p_spirv;
	return shader_from_stages(p_rd, { stage }, "NVIDIA Flow", dir, path);
}

RID shader_from_glsl(RenderingDevice *p_rd, const Pass &p_pass, uint64_t p_key) {
	String dir;
	const String path = cache_path(p_rd, p_key, dir);
	const RID cached = shader_from_cache(p_rd, path);
	if (cached.is_valid()) {
		return cached;
	}
	Ref<RDShaderFile> file;
	file.instantiate();
	ERR_FAIL_COND_V_MSG(file->parse_versions_from_text(p_pass.source) != OK, RID(), vformat("PhysXFlow3D: the %s shader failed to compile.", p_pass.name));
	Ref<RDShaderSPIRV> spirv = file->get_spirv();
	ERR_FAIL_COND_V(spirv.is_null(), RID());
	for (const RD::ShaderStage stage : { RD::SHADER_STAGE_COMPUTE, RD::SHADER_STAGE_VERTEX, RD::SHADER_STAGE_FRAGMENT }) {
		const String err = spirv->get_stage_compile_error(stage);
		ERR_FAIL_COND_V_MSG(!err.is_empty(), RID(), vformat("PhysXFlow3D: the %s shader: %s", p_pass.name, err));
	}
	return shader_from_stages(p_rd, file->get_spirv_stages(), "PhysXFlow3D " + p_pass.name, dir, path);
}

// The table's entry of a key, made with p_make where there is none.
template <typename T>
bool find_or_make(RenderingDevice *p_rd, uint64_t p_key, const String &p_name, bool p_pipeline, Made &r_made, T p_make) {
	RenderingDevice *none = nullptr;
	table_rd.compare_exchange_strong(none, p_rd);
	{
		MutexLock lock(table_mutex);
		while (true) {
			if (const Made *found = table.getptr(p_key)) {
				r_made = *found;
				reused++;
				return true;
			}
			if (!in_work.has(p_key)) {
				break;
			}
			table_changed.wait(lock);
		}
		in_work.insert(p_key);
	}
	const uint64_t start = OS::get_singleton()->get_ticks_usec();
	Made made;
	made.shader = p_make();
	if (made.shader.is_valid() && p_pipeline) {
		made.pipeline = p_rd->compute_pipeline_create(made.shader);
	}
	const bool ok = p_pipeline ? made.pipeline.is_valid() : made.shader.is_valid();
	if (!ok && made.shader.is_valid()) {
		// Only the render thread frees, and this may be a worker.
		RenderingServer::get_singleton()->call_on_render_thread(callable_mp(p_rd, &RenderingDevice::free_rid).bind(made.shader));
	}
	{
		MutexLock lock(table_mutex);
		in_work.erase(p_key);
		if (ok) {
			table.insert(p_key, made);
			built++;
		}
		table_changed.notify_all();
	}
	if (ok) {
		r_made = made;
	}
	if (!at_work) {
		late++; // A frame waited for it.
		print_verbose(vformat("PhysXFlow3D: pipeline %s (%s) made in %.1f ms while a frame waited.", String::num_uint64(p_key, 16), p_name, (OS::get_singleton()->get_ticks_usec() - start) / 1000.0));
	}
	return ok;
}

// What request() has under way.
struct Request {
	RenderingDevice *rd = nullptr;
	LocalVector<Vector<uint8_t>> spirv;
	LocalVector<Pass> passes;

	void make(uint32_t p_index, void *p_userdata) {
		if (OS::get_singleton()->get_main_loop() == nullptr) {
			return; // quitting, which waits for this
		}
		Made made;
		if (p_index < spirv.size()) {
			from_spirv(rd, spirv[p_index], "NVIDIA Flow", made);
		} else {
			from_glsl(rd, passes[p_index - spirv.size()], made);
		}
	}
};
bool requested = false;
WorkerThreadPool::TaskID request_task = WorkerThreadPool::INVALID_TASK_ID;

void request_run(void *p_request) {
	Request *r = static_cast<Request *>(p_request);
	const uint64_t start = OS::get_singleton()->get_ticks_usec();
	FlowBackend::list_pipelines(true, [](void *p_user, const uint8_t *p_spirv, uint32_t p_size) {
		Vector<uint8_t> code;
		code.resize(p_size);
		memcpy(code.ptrw(), p_spirv, p_size);
		static_cast<Request *>(p_user)->spirv.push_back(code); }, r);
	const uint64_t listed = OS::get_singleton()->get_ticks_usec();
	const int count = r->spirv.size() + r->passes.size();
	WorkerThreadPool *pool = WorkerThreadPool::get_singleton();
	const WorkerThreadPool::GroupID group = pool->add_template_group_task(r, &Request::make, (void *)nullptr, count, -1, false, "PhysXFlow3D pipelines");
	pool->wait_for_group_task_completion(group);
	print_verbose(vformat("PhysXFlow3D: %d pipelines ready in %d ms on worker threads (%d ms to list Flow's %d).", count, int((OS::get_singleton()->get_ticks_usec() - start) / 1000), int((listed - start) / 1000), r->spirv.size()));
	memdelete(r);
	FlowBackend::release_library();
	at_work = false;
	pipeline_hash_map_rd_compilations_in_flight.decrement();
}

} // namespace

bool is_shared(const RenderingDevice *p_rd) {
	const RenderingDevice *owner = table_rd;
	return owner == nullptr || owner == p_rd;
}

bool from_spirv(RenderingDevice *p_rd, const Vector<uint8_t> &p_spirv, const String &p_name, Made &r_made) {
	const uint64_t key = hash_bytes(p_spirv.ptr(), p_spirv.size());
	return find_or_make(p_rd, key, p_name, true, r_made, [&]() { return shader_from_spirv(p_rd, p_spirv, key); });
}

bool from_glsl(RenderingDevice *p_rd, const Pass &p_pass, Made &r_made) {
	const CharString text = p_pass.source.utf8();
	const uint64_t key = hash_bytes((const uint8_t *)text.ptr(), text.length());
	return find_or_make(p_rd, key, p_pass.name, p_pass.compute, r_made, [&]() { return shader_from_glsl(p_rd, p_pass, key); });
}

Made make_own(RenderingDevice *p_rd, const Vector<uint8_t> &p_spirv) {
	Made made;
	made.shader = shader_from_spirv(p_rd, p_spirv, hash_bytes(p_spirv.ptr(), p_spirv.size()));
	if (made.shader.is_valid()) {
		made.pipeline = p_rd->compute_pipeline_create(made.shader);
	}
	return made;
}

void request() {
	// At a fixed frame rate (movies, benches) time stands still while a frame waits, and every run must be the same.
	if (requested || !GLOBAL_GET("physics/physx_3d/flow/background_pipelines") || Engine::get_singleton()->is_frame_rate_fixed()) {
		return;
	}
	RenderingDevice *rd = RenderingServer::get_singleton() != nullptr ? RenderingServer::get_singleton()->get_rendering_device() : nullptr;
	if (rd == nullptr || !FlowContextRD::device_supported(rd, nullptr)) {
		return;
	}
	char err[512] = {};
	if (!FlowBackend::acquire_library(err, sizeof(err))) {
		return; // the grid says why
	}
	requested = true;
	at_work = true;
	pipeline_hash_map_rd_compilations_in_flight.increment();
	Request *r = memnew(Request);
	r->rd = rd;
	FlowScatterRD::list_passes(r->passes);
	FlowShimmerRD::list_passes(r->passes);
	PhysXFlowRenderEffect::list_passes(r->passes);
	request_task = WorkerThreadPool::get_singleton()->add_native_task(&request_run, r, false, "PhysXFlow3D pipelines");
}

bool is_ready() {
	if (at_work) {
		return false;
	}
	if (request_task != WorkerThreadPool::INVALID_TASK_ID) {
		WorkerThreadPool::get_singleton()->wait_for_task_completion(request_task);
		request_task = WorkerThreadPool::INVALID_TASK_ID;
	}
	return true;
}

void free_all() {
	if (request_task != WorkerThreadPool::INVALID_TASK_ID) {
		WorkerThreadPool::get_singleton()->wait_for_task_completion(request_task);
		request_task = WorkerThreadPool::INVALID_TASK_ID;
	}
	MutexLock lock(table_mutex);
	RenderingDevice *rd = table_rd;
	for (const KeyValue<uint64_t, Made> &kv : table) {
		if (kv.value.pipeline.is_valid()) {
			rd->free_rid(kv.value.pipeline);
		}
		rd->free_rid(kv.value.shader);
	}
	table.clear();
	table_rd = nullptr;
}

void get_counts(int &r_built, int &r_reused, int &r_late) {
	r_built = built;
	r_reused = reused;
	r_late = late;
}

} // namespace FlowPipelinesRD
