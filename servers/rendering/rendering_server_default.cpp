/**************************************************************************/
/*  rendering_server_default.cpp                                          */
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

#include "rendering_server_default.h"

#include "core/object/callable_mp.h"
#include "core/os/frame_cpu_stats.h"
#include "core/os/os.h"
#include "core/profiling/profiling.h"
#include "servers/display/display_server.h"
#include "servers/rendering/renderer_canvas_cull.h"
#include "servers/rendering/renderer_scene_cull.h"
#include "servers/rendering/rendering_compile_counters.h"
#include "servers/rendering/rendering_device.h"
#include "servers/rendering/rendering_server_globals.h"

#ifndef XR_DISABLED
#include "servers/xr/xr_server.h"
#endif

#ifdef STREAMLINE_ENABLED
#include "drivers/streamline/streamline_context.h"
#endif

// careful, these may run in different threads than the rendering server

/* FREE */

void RenderingServerDefault::_free(RID p_rid) {
	if (unlikely(p_rid.is_null())) {
		return;
	}
	RSG::scene->mesh_parts_free(p_rid); // A mesh's parts (no-op for anything else).
	RSG::scene->multimesh_impostor_free(p_rid); // A crowd's cards (the same).
	if (RSG::utilities->free(p_rid)) {
		return;
	}
	if (RSG::canvas->free(p_rid)) {
		return;
	}
	if (RSG::viewport->free(p_rid)) {
		return;
	}
	if (RSG::scene->free(p_rid)) {
		return;
	}
}

/* EVENT QUEUING */

void RenderingServerDefault::request_frame_drawn_callback(const Callable &p_callable) {
	frame_drawn_callbacks.push_back(p_callable);
}

void RenderingServerDefault::_draw(bool p_swap_buffers, double frame_step, void *p_frame_token) {
	const uint64_t draw_begin = create_thread && FrameCpuStats::enabled() ? OS::get_singleton()->get_ticks_usec() : 0;
#ifdef STREAMLINE_ENABLED
	StreamlineContext::get().render_token = (sl::FrameToken *)p_frame_token;
#endif

	GodotProfileZoneGroupedFirst(_profile_zone, "rasterizer->begin_frame");
	{
		MutexLock lock(shader_time_mutex);
		if (shader_time_is_pending) {
			// begin_frame() adds this frame's step, so the frame draws at exactly the time asked for.
			RSG::rasterizer->set_total_time(shader_time_pending - frame_step);
			shader_time_is_pending = false;
		}
	}
	{
		FRAME_CPU_SCOPE(DRAW_BEGIN_FRAME);
		RSG::rasterizer->begin_frame(frame_step);
	}

	TIMESTAMP_BEGIN()

	const bool time_gpu_frame = OS::get_singleton()->wants_frame_gpu_time() && RenderingDevice::get_singleton() != nullptr;
	if (time_gpu_frame) {
		RSG::utilities->capture_timestamp("frame_gpu_begin");
	}

	uint64_t time_usec = OS::get_singleton()->get_ticks_usec();

	RENDER_TIMESTAMP("Prepare Render Frame");

#ifndef XR_DISABLED
	GodotProfileZoneGrouped(_profile_zone, "xr_server->pre_render");
	XRServer *xr_server = XRServer::get_singleton();
	if (xr_server != nullptr) {
		// Let XR server know we're about to render a frame.
		xr_server->pre_render();
	}
#endif // XR_DISABLED

	GodotProfileZoneGrouped(_profile_zone, "scene->update");
	RSG::scene->update(); //update scenes stuff before updating instances
	GodotProfileZoneGrouped(_profile_zone, "canvas->update");
	{
		FRAME_CPU_SCOPE(SETUP_CANVAS);
		RSG::canvas->update();
	}

	frame_setup_time = double(OS::get_singleton()->get_ticks_usec() - time_usec) / 1000.0;
	if (unlikely(FrameCpuStats::enabled())) {
		FrameCpuStats::add(FrameCpuStats::DRAW_SETUP, OS::get_singleton()->get_ticks_usec() - time_usec);
	}

	GodotProfileZoneGrouped(_profile_zone, "particles_storage->update_particles");
	{
		FRAME_CPU_SCOPE(DRAW_PARTICLES);
		RSG::particles_storage->update_particles(); //need to be done after instances are updated (colliders and particle transforms), and colliders are rendered
	}

	GodotProfileZoneGrouped(_profile_zone, "scene->render_probes");
	{
		FRAME_CPU_SCOPE(DRAW_PROBES);
		RSG::scene->render_probes();
	}

	GodotProfileZoneGrouped(_profile_zone, "viewport->draw_viewports");
	{
		FRAME_CPU_SCOPE(DRAW_VIEWPORTS);
		RSG::viewport->draw_viewports(p_swap_buffers);
	}

	GodotProfileZoneGrouped(_profile_zone, "canvas_render->update");
	{
		FRAME_CPU_SCOPE(DRAW_CANVAS_RENDER);
		RSG::canvas_render->update();
	}

	if (time_gpu_frame) {
		RSG::utilities->capture_timestamp("frame_gpu_end");
	}

	GodotProfileZoneGrouped(_profile_zone, "rasterizer->end_frame");
	{
		FRAME_CPU_SCOPE(DRAW_END_FRAME);
		RSG::rasterizer->end_frame(p_swap_buffers);
	}

#ifndef XR_DISABLED
	if (xr_server != nullptr) {
		GodotProfileZone("xr_server->end_frame");
		// let our XR server know we're done so we can get our frame timing
		xr_server->end_frame();
	}
#endif // XR_DISABLED

	GodotProfileZoneGrouped(_profile_zone, "update_visibility_notifiers");
	{
		FRAME_CPU_SCOPE(DRAW_NOTIFIERS);
		RSG::canvas->update_visibility_notifiers();
		RSG::scene->update_visibility_notifiers();
	}
	const uint64_t post_steps_begin = FrameCpuStats::enabled() ? OS::get_singleton()->get_ticks_usec() : 0;

	GodotProfileZoneGrouped(_profile_zone, "post_draw_steps");
	if (create_thread) {
		callable_mp(this, &RenderingServerDefault::_run_post_draw_steps).call_deferred();
	} else {
		FrameCpuStats::pass("(after the draw: who waited for the frame)");
		_run_post_draw_steps();
		FrameCpuStats::pass("(after the draw: the frame's times and memory)");
	}

	if (RSG::utilities->get_captured_timestamps_count()) {
		GodotProfileZoneGrouped(_profile_zone, "frame_profile");
		Vector<RenderingServerTypes::FrameProfileArea> new_profile;
		if (RSG::utilities->capturing_timestamps) {
			new_profile.resize(RSG::utilities->get_captured_timestamps_count());
		}

		uint64_t base_cpu = RSG::utilities->get_captured_timestamp_cpu_time(0);
		uint64_t base_gpu = RSG::utilities->get_captured_timestamp_gpu_time(0);
		uint64_t frame_gpu_begin = 0;
		uint32_t profile_size = 0;
		uint64_t last_gpu = base_gpu;
		for (uint32_t i = 0; i < RSG::utilities->get_captured_timestamps_count(); i++) {
			uint64_t time_cpu = RSG::utilities->get_captured_timestamp_cpu_time(i);
			uint64_t time_gpu = RSG::utilities->get_captured_timestamp_gpu_time(i);

			String name = RSG::utilities->get_captured_timestamp_name(i);

			if (name.begins_with("vp_") || name.begins_with(">vp_") || name.begins_with("<vp_")) {
				RSG::viewport->handle_timestamp(name, time_cpu, time_gpu);
			} else if (name == "frame_gpu_begin") {
				frame_gpu_begin = time_gpu;
			} else if (name == "frame_gpu_end") {
				// A mobile GPU starts on a frame's vertices while it still shades the one before: that time belongs to the other frame.
				const uint64_t begin = MAX(frame_gpu_begin, frame_gpu_end_before);
				if (frame_gpu_begin != 0 && time_gpu > begin) {
					OS::get_singleton()->add_frame_gpu_time(time_gpu - begin);
				}
				frame_gpu_end_before = MAX(frame_gpu_end_before, time_gpu); // (0: not written)
			}

			// One that the GPU has not written (0) reads as no time since the one before it.
			if (time_gpu == 0) {
				time_gpu = last_gpu;
			} else if (base_gpu == 0) {
				base_gpu = time_gpu;
			}
			last_gpu = time_gpu;

			if (RSG::utilities->capturing_timestamps && !name.begins_with("frame_gpu_")) {
				RenderingServerTypes::FrameProfileArea &area = new_profile.write[profile_size++];
				area.gpu_msec = double((time_gpu - base_gpu) / 1000) / 1000.0;
				area.cpu_msec = double(time_cpu - base_cpu) / 1000.0;
				area.name = name;
			}
		}
		new_profile.resize(profile_size);

		frame_profile = new_profile;
	}

	frame_profile_frame = RSG::utilities->get_captured_timestamps_frame();

	if (print_gpu_profile) {
		GodotProfileZoneGrouped(_profile_zone, "gpu_profile");
		if (print_frame_profile_ticks_from == 0) {
			print_frame_profile_ticks_from = OS::get_singleton()->get_ticks_usec();
		}
		double total_time = 0.0;

		// Async-aware profiles (RD_PROFILE_ASYNC=1) name timestamps on an async queue "[lane] pass": each interval ends
		// at the next timestamp of the same lane, so a lane's passes and the main queue's overlap in time.
		LocalVector<int> next_in_lane;
		next_in_lane.resize(frame_profile.size());
		{
			HashMap<String, int> lane_next;
			for (int i = frame_profile.size() - 1; i >= 0; i--) {
				const String &n = frame_profile[i].name;
				const int close = n.begins_with("[") ? n.find("] ") : -1;
				const String lane = close > 0 ? n.substr(0, close + 1) : String();
				HashMap<String, int>::Iterator it = lane_next.find(lane);
				next_in_lane[i] = it ? it->value : -1;
				lane_next[lane] = i;
			}
		}
		HashMap<String, float> frame_task_time;
		for (int i = 0; i < frame_profile.size() - 1; i++) {
			String name = frame_profile[i].name;
			const int close = name.begins_with("[") ? name.find("] ") : -1;
			const String pass = close > 0 ? name.substr(close + 2) : name;
			if (pass.is_empty() || next_in_lane[i] < 0) {
				continue;
			}
			if (pass[0] == '<' || pass[0] == '>') {
				// Work recorded after a group's marker and before the next pass has no name of its own. It is in the
				// total, so it gets a line too. A lane's end marker is followed by idle time, not work.
				if (close > 0) {
					continue;
				}
				// The shadow turns' marker ends in a slot number, a new one each frame: one line for all of them.
				const String group = pass.begins_with("<vp_turns_end ") ? String("vp_turns_end") : pass.substr(1).strip_edges();
				name = vformat(pass[0] == '<' ? "(unnamed, after %s)" : "(unnamed, in %s)", group);
			}

			double time = frame_profile[next_in_lane[i]].gpu_msec - frame_profile[i].gpu_msec;

			if (print_gpu_profile_task_time.has(name)) {
				print_gpu_profile_task_time[name] += time;
			} else {
				print_gpu_profile_task_time[name] = time;
			}
			HashMap<String, float>::Iterator it = frame_task_time.find(name);
			if (it) {
				it->value += time;
			} else {
				frame_task_time.insert(name, time);
			}
		}

		if (frame_profile.size()) {
			total_time = frame_profile[frame_profile.size() - 1].gpu_msec;
			const int parity = frame_profile_frame & 1;
			print_gpu_profile_parity_time[parity] += total_time;
			print_gpu_profile_parity_count[parity]++;
			if (total_time > print_gpu_profile_longest) {
				print_gpu_profile_longest = total_time;
				print_gpu_profile_longest_task_time = frame_task_time;
			}
		}

		uint64_t ticks_elapsed = OS::get_singleton()->get_ticks_usec() - print_frame_profile_ticks_from;
		print_frame_profile_frame_count++;
		if (ticks_elapsed > 1000000) {
			// One write for the whole table: a write a line took 18 ms of the frame it measures (Windows PC, log to a file).
			String table = "GPU PROFILE (total " + rtos(total_time) + "ms): ";

			float print_threshold = 0.01;
			for (const KeyValue<String, float> &E : print_gpu_profile_task_time) {
				double time = E.value / double(print_frame_profile_frame_count);
				if (time > print_threshold) {
					table += "\n\t-" + E.key + ": " + rtos(time) + "ms";
				}
			}
			const uint32_t *counts = print_gpu_profile_parity_count;
			if (counts[0] > 0 && counts[1] > 0) {
				// Work that takes turns (sky, far shadow cascades) makes every other frame longer.
				table += vformat("\nGPU PROFILE FRAMES mean %.2fms, even %.2fms, odd %.2fms, longest %.2fms. What the longest had over the mean:",
						(print_gpu_profile_parity_time[0] + print_gpu_profile_parity_time[1]) / (counts[0] + counts[1]),
						print_gpu_profile_parity_time[0] / counts[0], print_gpu_profile_parity_time[1] / counts[1], print_gpu_profile_longest);
				for (const KeyValue<String, float> &E : print_gpu_profile_longest_task_time) {
					const double over = E.value - print_gpu_profile_task_time[E.key] / double(print_frame_profile_frame_count);
					if (over > 0.1) {
						table += vformat(" [%s +%.2f]", E.key, over);
					}
				}
			}
			print_line(table);
			print_gpu_profile_task_time.clear();
			print_gpu_profile_longest_task_time.clear();
			print_gpu_profile_longest = 0.0;
			for (int i = 0; i < 2; i++) {
				print_gpu_profile_parity_time[i] = 0.0;
				print_gpu_profile_parity_count[i] = 0;
			}
			print_frame_profile_ticks_from = OS::get_singleton()->get_ticks_usec();
			print_frame_profile_frame_count = 0;
		}
	}

	GodotProfileZoneGrouped(_profile_zone, "memory_info");
	RSG::utilities->update_memory_info();
	if (post_steps_begin) {
		FrameCpuStats::add(FrameCpuStats::DRAW_POST_STEPS, OS::get_singleton()->get_ticks_usec() - post_steps_begin);
		FrameCpuStats::pass("(between draws: queued calls, waiting for them)");
	}
	if (unlikely(draw_begin != 0)) {
		FrameCpuStats::draw_usec.fetch_add(OS::get_singleton()->get_ticks_usec() - draw_begin, std::memory_order_relaxed);
	}
}

void RenderingServerDefault::_run_post_draw_steps() {
	while (frame_drawn_callbacks.front()) {
		Callable c = frame_drawn_callbacks.front()->get();
		Variant result;
		Callable::CallError ce;
		c.callp(nullptr, 0, result, ce);
		if (ce.error != Callable::CallError::CALL_OK) {
			String err = Variant::get_callable_error_text(c, nullptr, 0, ce);
			ERR_PRINT("Error calling frame drawn function: " + err);
		}

		frame_drawn_callbacks.pop_front();
	}

	emit_signal(SNAME("frame_post_draw"));
}

double RenderingServerDefault::get_frame_setup_time_cpu() const {
	return frame_setup_time;
}

bool RenderingServerDefault::has_changed() const {
	return changes.load(std::memory_order_relaxed);
}

void RenderingServerDefault::_init() {
	RSG::threaded = create_thread;

	RSG::canvas = memnew(RendererCanvasCull);
	RSG::viewport = memnew(RendererViewport);
	RendererSceneCull *sr = memnew(RendererSceneCull);
	RSG::camera_attributes = memnew(RendererCameraAttributes);
	RSG::scene = sr;
	RSG::rasterizer = RendererCompositor::create();
	RSG::utilities = RSG::rasterizer->get_utilities();
	RSG::rasterizer->initialize();
	RSG::light_storage = RSG::rasterizer->get_light_storage();
	RSG::material_storage = RSG::rasterizer->get_material_storage();
	RSG::mesh_storage = RSG::rasterizer->get_mesh_storage();
	RSG::particles_storage = RSG::rasterizer->get_particles_storage();
	RSG::texture_storage = RSG::rasterizer->get_texture_storage();
	RSG::gi = RSG::rasterizer->get_gi();
	RSG::fog = RSG::rasterizer->get_fog();
	RSG::canvas_render = RSG::rasterizer->get_canvas();
	sr->set_scene_render(RSG::rasterizer->get_scene());
}

void RenderingServerDefault::_finish() {
	if (test_cube.is_valid()) {
		free_rid(test_cube);
	}

	RSG::canvas->finalize();
	memdelete(RSG::canvas);
	RSG::rasterizer->finalize();
	memdelete(RSG::viewport);
	memdelete(RSG::rasterizer);
	memdelete(RSG::scene);
	memdelete(RSG::camera_attributes);
}

void RenderingServerDefault::init() {
	if (create_thread) {
		print_verbose("RenderingServerWrapMT: Starting render thread");
		DisplayServer::get_singleton()->release_rendering_thread();
		WorkerThreadPool::TaskID tid = WorkerThreadPool::get_singleton()->add_task(callable_mp(this, &RenderingServerDefault::_thread_loop), true, "Rendering Server pump task", true);
		command_queue.set_pump_task_id(tid);
		command_queue.set_frame_cpu_stats(true);
		command_queue.push(this, &RenderingServerDefault::_assign_mt_ids, tid);
		command_queue.push_and_sync(this, &RenderingServerDefault::_init);
		DEV_ASSERT(server_task_id == tid);
	} else {
		server_thread = Thread::MAIN_ID;
		_init();
	}
}

void RenderingServerDefault::finish() {
	if (create_thread) {
		command_queue.push(this, &RenderingServerDefault::_finish);
		command_queue.push(this, &RenderingServerDefault::_thread_exit);
		if (server_task_id != WorkerThreadPool::INVALID_TASK_ID) {
			WorkerThreadPool::get_singleton()->wait_for_task_completion(server_task_id);
			server_task_id = WorkerThreadPool::INVALID_TASK_ID;
		}
		server_thread = Thread::MAIN_ID;

		RenderingDevice *rd = RenderingDevice::get_singleton();
		if (rd) {
			// The render thread is gone: hand the main RD back to the main thread, which frees it
			// with the display server. Otherwise its finalize() fails the render-thread guard and
			// the device is never torn down (_assign_mt_ids moved it to the render thread).
			rd->make_current();
		}
	} else {
		_finish();
	}
}

/* STATUS INFORMATION */

uint64_t RenderingServerDefault::get_rendering_info(RSE::RenderingInfo p_info) {
	if (p_info == RSE::RENDERING_INFO_TOTAL_OBJECTS_IN_FRAME) {
		return RSG::viewport->get_total_objects_drawn();
	} else if (p_info == RSE::RENDERING_INFO_TOTAL_PRIMITIVES_IN_FRAME) {
		return RSG::viewport->get_total_primitives_drawn();
	} else if (p_info == RSE::RENDERING_INFO_TOTAL_DRAW_CALLS_IN_FRAME) {
		return RSG::viewport->get_total_draw_calls_used();
	} else if (p_info == RSE::RENDERING_INFO_PIPELINE_COMPILATIONS_CANVAS) {
		return RSG::canvas_render->get_pipeline_compilations(RSE::PIPELINE_SOURCE_CANVAS);
	} else if (p_info == RSE::RENDERING_INFO_PIPELINE_COMPILATIONS_MESH) {
		return RSG::canvas_render->get_pipeline_compilations(RSE::PIPELINE_SOURCE_MESH) + RSG::scene->get_pipeline_compilations(RSE::PIPELINE_SOURCE_MESH);
	} else if (p_info == RSE::RENDERING_INFO_PIPELINE_COMPILATIONS_SURFACE) {
		return RSG::scene->get_pipeline_compilations(RSE::PIPELINE_SOURCE_SURFACE);
	} else if (p_info == RSE::RENDERING_INFO_PIPELINE_COMPILATIONS_DRAW) {
		return RSG::canvas_render->get_pipeline_compilations(RSE::PIPELINE_SOURCE_DRAW) + RSG::scene->get_pipeline_compilations(RSE::PIPELINE_SOURCE_DRAW);
	} else if (p_info == RSE::RENDERING_INFO_PIPELINE_COMPILATIONS_SPECIALIZATION) {
		return RSG::canvas_render->get_pipeline_compilations(RSE::PIPELINE_SOURCE_SPECIALIZATION) + RSG::scene->get_pipeline_compilations(RSE::PIPELINE_SOURCE_SPECIALIZATION);
	} else if (p_info == RSE::RENDERING_INFO_PIPELINE_COMPILES_IN_FLIGHT) {
		return rendering_rt_compiles_in_flight.get() + RSG::utilities->get_rendering_info(p_info);
	} else if (p_info == RSE::RENDERING_INFO_PIPELINE_COMPILES_FINISHED) {
		return rendering_compiles_finished.get();
	}
	return RSG::utilities->get_rendering_info(p_info);
}

BitField<RSE::RenderingNotReadyReason> RenderingServerDefault::get_rendering_not_ready_reasons() {
	if (Thread::get_caller_id() != server_thread) {
		// Asked every frame while something loads (BootSplash, projects), when a wait for the render thread is a whole
		// frame. "Not ready" may be the last answer, asked again meanwhile; "ready" is only ever a new one, so a change
		// made just before is never missed.
		const uint32_t last = not_ready_answer.load();
		if (last != 0) {
			if (!not_ready_asked.exchange(true)) {
				command_queue.push(this, &RenderingServerDefault::_answer_not_ready);
			}
			return BitField<RSE::RenderingNotReadyReason>(last);
		}
		BitField<RSE::RenderingNotReadyReason> ret;
		command_queue.push_and_ret(RSG::scene, &RenderingMethod::get_not_ready_reasons, &ret);
#ifdef DEBUG_ENABLED
		if (unlikely(ServerSyncStats::enabled() && Thread::is_main_thread())) {
			ServerSyncStats::note(__FUNCTION__);
		}
#endif
		not_ready_answer.store(uint32_t(ret));
		return ret;
	}
	command_queue.flush_if_pending();
	return RSG::scene->get_not_ready_reasons();
}

void RenderingServerDefault::_answer_not_ready() {
	not_ready_asked.store(false);
	not_ready_answer.store(uint32_t(RSG::scene->get_not_ready_reasons()));
}

RenderingDeviceEnums::DeviceType RenderingServerDefault::get_video_adapter_type() const {
	return RSG::utilities->get_video_adapter_type();
}

void RenderingServerDefault::set_frame_profiling_enabled(bool p_enable) {
	RSG::utilities->capturing_timestamps = p_enable;
}

uint64_t RenderingServerDefault::get_frame_profile_frame() {
	return frame_profile_frame;
}

Vector<RenderingServerTypes::FrameProfileArea> RenderingServerDefault::get_frame_profile() {
	return frame_profile;
}

/* TESTING */

Color RenderingServerDefault::get_default_clear_color() {
	return RSG::texture_storage->get_default_clear_color();
}

void RenderingServerDefault::set_default_clear_color(const Color &p_color) {
	RSG::texture_storage->set_default_clear_color(p_color);
}

#ifndef DISABLE_DEPRECATED
bool RenderingServerDefault::has_feature(RSE::Features p_feature) const {
	return false;
}
#endif

void RenderingServerDefault::sdfgi_set_debug_probe_select(const Vector3 &p_position, const Vector3 &p_dir) {
	RSG::scene->sdfgi_set_debug_probe_select(p_position, p_dir);
}

void RenderingServerDefault::set_shader_time(double p_seconds) {
	MutexLock lock(shader_time_mutex);
	shader_time_pending = p_seconds;
	shader_time_is_pending = true;
}

void RenderingServerDefault::set_print_gpu_profile(bool p_enable) {
	RSG::utilities->capturing_timestamps = p_enable;
	print_gpu_profile = p_enable;
}

RID RenderingServerDefault::get_test_cube() {
	if (!test_cube.is_valid()) {
		test_cube = _make_test_cube();
	}
	return test_cube;
}

bool RenderingServerDefault::has_os_feature(const String &p_feature) const {
	if (RSG::utilities) {
		return RSG::utilities->has_os_feature(p_feature);
	} else {
		return false;
	}
}

void RenderingServerDefault::set_debug_generate_wireframes(bool p_generate) {
	RSG::utilities->set_debug_generate_wireframes(p_generate);
}

bool RenderingServerDefault::is_low_end() const {
	return RendererCompositor::is_low_end();
}

Size2i RenderingServerDefault::get_maximum_viewport_size() const {
	if (RSG::utilities) {
		return RSG::utilities->get_maximum_viewport_size();
	} else {
		return Size2i();
	}
}

void RenderingServerDefault::_assign_mt_ids(WorkerThreadPool::TaskID p_pump_task_id) {
	server_thread = Thread::get_caller_id();
	server_task_id = p_pump_task_id;

	RenderingDevice *rd = RenderingDevice::get_singleton();
	if (rd) {
		// This is needed because the main RD is created on the main thread.
		rd->make_current();
	}
}

void RenderingServerDefault::_thread_exit() {
	exit = true;
}

void RenderingServerDefault::_thread_loop() {
	DisplayServer::get_singleton()->gl_window_make_current(DisplayServerEnums::MAIN_WINDOW_ID); // Move GL to this thread.

	while (!exit) {
		WorkerThreadPool::get_singleton()->yield();
		command_queue.flush_all();
	}

	DisplayServer::get_singleton()->release_rendering_thread();
}

/* INTERPOLATION */

void RenderingServerDefault::set_physics_interpolation_enabled(bool p_enabled) {
	RSG::canvas->set_physics_interpolation_enabled(p_enabled);
	RSG::scene->set_physics_interpolation_enabled(p_enabled);
}

/* EVENT QUEUING */

void RenderingServerDefault::sync() {
	if (create_thread) {
		command_queue.sync();
	} else {
		command_queue.flush_all(); // Flush all pending from other threads.
	}
}

void RenderingServerDefault::draw(bool p_present, double frame_step) {
	ERR_FAIL_COND_MSG(!Thread::is_main_thread(), "Manually triggering the draw function from the RenderingServer can only be done on the main thread. Call this function from the main thread or use call_deferred().");
	// Needs to be done before changes is reset to 0, to not force the editor to redraw.
	RS::get_singleton()->emit_signal(SNAME("frame_pre_draw"));
	changes.store(false, std::memory_order_relaxed);
	// Captured here: the main thread swaps the token before the render thread reaches this draw.
	void *frame_token = nullptr;
#ifdef STREAMLINE_ENABLED
	frame_token = StreamlineContext::get().last_token;
#endif
	if (create_thread) {
		command_queue.push(this, &RenderingServerDefault::_draw, p_present, frame_step, frame_token);
	} else {
		_draw(p_present, frame_step, frame_token);
	}
}

void RenderingServerDefault::tick() {
	RSG::canvas->tick();
	RSG::scene->tick();
}

void RenderingServerDefault::pre_draw(bool p_will_draw) {
	RSG::scene->pre_draw(p_will_draw);
}

void RenderingServerDefault::_call_on_render_thread(const Callable &p_callable) {
	p_callable.call();
}

RenderingServerDefault::RenderingServerDefault(bool p_create_thread) {
	RenderingServer::init();

	create_thread = p_create_thread;
}

RenderingServerDefault::~RenderingServerDefault() {
}
