#!/usr/bin/env python3
# This file is part of Berlenga. SPDX-License-Identifier: MPL-2.0
"""Nsight GPU Trace from the command line: one frame of a settled view, and what its shader threads wait for (docs/NSIGHT.md).

    python tools/nsight.py list
    python tools/nsight.py capture floor_pt --kind shaders --exe EDITOR.console.exe --repo CHECKOUT --out DIR
    python tools/nsight.py capture myview --kind units --exe ... --project FOLDER --ready "TEXT" --args "ENGINE AND SCENE ARGUMENTS" --out DIR
    python tools/nsight.py table DIR
    python tools/nsight.py shaders DIR

capture: launches the view without Nsight first (fills the shader caches, reads the card's clock), then under ngfx. A capture counts
only if the view had been drawing for 15 s and, for --kind shaders, the shader profiler was really on. After a capture that was broken
off, the view is launched once more to see whether the card kept Nsight's lower clock. Only programs this script started are stopped.
table: every export under DIR: passes by time with the busiest unit, and for the slowest shader passes what the threads wait for.
shaders: the shader samples of every --kind shaders capture under DIR, by shader and by source line, as CSV beside the capture. ngfx
does not export them; ngfx-mcp, an alpha that comes with Nsight Graphics 2026.4, reads them out of the finished capture.
Written for Nsight Graphics 2026.4 on Ada (RTX 40); on another card check the metric sets with ngfx --help-all."""

import argparse
import csv
import glob
import json
import os
import re
import shutil
import signal
import subprocess
import sys
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__))) # python -I leaves this folder out
from run_slot import write_override # noqa: E402

WINDOWS = os.name == "nt"

VALLEY = ("--disable-vsync --path . --resolution 2560x1440 -- --layout=valley --weather=clear --snow=none --trees=none --month=7 --cloud-cover=0.25 "
		"--weather-props=wave_clouds:false,cloud_cell_table:true,cloud_sky_vis:true --sky-params=cloud_contrail_traffic:0 --fov=60 --time=11 --rocks=off "
		"--min-settle=450 --realtime=0.75 --frames=48 --settle-max=20000 ")
FLOOR = "--cam=84,-1.7,-1282 --look=200,-20,-1400 "
MEADOW = "--disable-vsync --fixed-fps 30 --path . --resolution 2560x1440 -- --bamboo-shot --weather --wind=7,0 --day=200 --cell-table --sky-vis --frames=48 --realtime=0.75 "
# name: (folder in the checkout, arguments, frames to let pass before the capture)
VIEWS = {
	"floor_pt": ("docs/bench/landscape", VALLEY + FLOOR, 3500),
	"floor_raster": ("docs/bench/landscape", VALLEY + FLOOR + "--raster ", 3500),
	"high_pt": ("docs/bench/landscape", VALLEY + "--cam=389.7,349.6,-1439.6 --look=446.3,334.6,-1459.7 ", 3500),
	"slope_pt": ("docs/bench/landscape", VALLEY + "--cam=-110,-1.7,-714 --look=-32,-5,-900 --stand ", 3500),
	"meadow_pt": ("docs/bench/grass", MEADOW, 1200),
	"meadow_raster": ("docs/bench/grass", MEADOW + "--raster ", 1200),
}
# Both benches print this as their timed frames begin; the timed frames never end here, so a late start cannot miss the view.
READY = "TIMING_SHADERS ready"
TIMED = "--time-frames=%d --out=%s "

# Ada's metric sets: 0 Async Compute Triage (refuses the shader profiler), 1 Throughput Metrics, 2 Top-Level Triage.
KINDS = {
	"shaders": ["--metric-set-id=2", "--real-time-shader-profiler"],
	"units": ["--metric-set-id=1", "--multi-pass-metrics", "--disable-collect-shader-pipelines", "--disable-collect-external-shader-debug-info"],
}
KINDS["draws"] = KINDS["units"] + ["--time-every-action"]


def read(path):
	try:
		with open(path, "rb") as f:
			data = f.read()
	except OSError:
		return ""
	return data.decode("utf-16" if data[:2] in (b"\xff\xfe", b"\xfe\xff") else "utf-8", "replace")


def editors(exe):
	"""{process id: path} of every running program from the editor's folder."""
	if WINDOWS:
		text = subprocess.run(["powershell", "-NoProfile", "-Command",
				"Get-Process | Where-Object Path | ForEach-Object { \"$($_.Id)|$($_.Path)\" }"], capture_output=True, text=True).stdout
	else:
		text = "".join("%s|%s\n" % (p.split("/")[2], os.path.realpath(p)) for p in glob.glob("/proc/[0-9]*/exe"))
	folder = os.path.normcase(os.path.dirname(os.path.abspath(exe)))
	found = {}
	for line in text.splitlines():
		pid, _, path = line.partition("|")
		if path and os.path.normcase(os.path.dirname(path)) == folder:
			found[int(pid)] = path
	return found


def start(command, cwd, log):
	return subprocess.Popen(command, cwd=cwd, stdout=log, stderr=subprocess.STDOUT, **({} if WINDOWS else {"start_new_session": True}))


def stop(process, exe):
	"""The process with what it started, then any editor its tree has lost: none ran before, main() checked."""
	if WINDOWS:
		subprocess.run(["taskkill", "/pid", str(process.pid), "/t", "/f"], capture_output=True)
	else:
		try:
			os.killpg(process.pid, signal.SIGKILL)
		except ProcessLookupError:
			pass
	process.wait()
	time.sleep(2)
	for pid in editors(exe):
		if WINDOWS:
			subprocess.run(["taskkill", "/pid", str(pid), "/t", "/f"], capture_output=True)
		else:
			os.kill(pid, signal.SIGKILL)


def clock_mhz():
	smi = shutil.which("nvidia-smi")
	if not smi:
		return 0
	text = subprocess.run([smi, "--query-gpu=clocks.gr", "--format=csv,noheader,nounits"], capture_output=True, text=True).stdout
	return int(text.split()[0]) if text.split() and text.split()[0].isdigit() else 0


def plain_launch(view, out, limit_s, debug_info):
	"""The view without Nsight. Returns (why it failed or "", the card's highest clock once the view was drawing, in MHz)."""
	os.makedirs(out, exist_ok=True)
	path = os.path.join(out, "plain.log")
	line = ["--gpu-markers"] + (["--generate-spirv-debug-info"] if debug_info else []) + view["args"].split()
	if view["timed"]:
		line += (TIMED % (600, out.replace("\\", "/") + "/plain.png")).split()
	begin, ready, clocks = time.time(), 0.0, [0]
	with open(path, "wb") as log:
		process = start([view["exe"]] + line, view["folder"], log)
		try:
			while time.time() - begin < limit_s and process.poll() is None:
				time.sleep(1)
				if not ready and view["ready"] in read(path):
					ready = time.time()
				if ready:
					clocks.append(clock_mhz())
				if ready and time.time() - ready > 20:
					break
		finally:
			stop(process, view["exe"])
	return "" if ready else "the launch without Nsight never drew the view, see %s" % path, max(clocks)


def capture(view, kind, ngfx, out, frames, limit_s, architecture):
	"""One launch under ngfx. Returns why it does not count, or ""."""
	os.makedirs(out, exist_ok=True)
	slashed = out.replace("\\", "/")
	line = "--gpu-markers --log-file %s/godot.log " % slashed + ("--generate-spirv-debug-info " if kind == "shaders" else "") + view["args"]
	if view["timed"]:
		line += " " + TIMED % (100000, slashed + "/view.png")
	command = [ngfx, "--activity", "GPU Trace Profiler", "--exe", view["exe"], "--dir", view["folder"].replace("\\", "/"), "--args", line,
		"--start-after-frames", str(frames), "--limit-to-frames", "1", "--auto-export", "--architecture=" + architecture,
		# The defaults give up 240 s after ngfx began to count frames, while shaders with debug information still compile.
		"--no-timeout", "--trace-timeout", str(int(limit_s)),
		# The default locks the card to its base clock, and a capture that is broken off can leave that lock on.
		"--set-gpu-clocks", "unaltered"] + KINDS[kind] + ["--output-dir", slashed]
	log = os.path.join(out, "ngfx.out.txt")
	begin, ready, traced = time.time(), 0.0, 0.0
	with open(log, "wb") as f:
		process = start(command, None, f)
		try:
			while time.time() - begin < limit_s:
				time.sleep(2)
				said = read(log) + read(os.path.join(out, "godot.log"))
				if not ready and view["ready"] in said:
					ready = time.time()
				if "it will be disabled" in said:
					return "this metric set does not take the shader profiler, see ngfx.out.txt"
				if re.search("Lost the device|VK_ERROR_DEVICE_LOST|CrashHandlerException", said):
					return "the program crashed or lost the device"
				if "Data fetching never started" in said:
					return "ngfx gave up waiting, see ngfx.out.txt"
				if not traced and glob.glob(os.path.join(out, "**", "*.ngfx-gputrace"), recursive=True):
					traced = time.time()
				if glob.glob(os.path.join(out, "**", "GPUTRACE_REGIMES.xls"), recursive=True):
					time.sleep(8) # The other tables are written beside it.
					break
				if process.poll() is not None:
					break
		finally:
			stop(process, view["exe"])
	info = "".join(read(p) for p in glob.glob(os.path.join(out, "**", "REPRO_INFO.xls"), recursive=True))
	if not info:
		return "no trace after %d s, see ngfx.out.txt" % (time.time() - begin)
	if not ready or (traced or time.time()) - ready < 15:
		return "TOO EARLY: the view was not drawing yet"
	if kind == "shaders" and not re.search(r"Real-Time Shader Profiler\s+Enabled", info):
		return "the shader profiler was off, see REPRO_INFO.xls"
	return ""


def run_capture(args):
	if args.view in VIEWS and not args.args:
		folder, line, frames = VIEWS[args.view]
		view = {"folder": os.path.join(args.repo, folder), "args": line, "ready": READY, "timed": True}
	elif args.args and args.project and args.ready:
		view, frames = {"folder": args.project, "args": args.args, "ready": args.ready, "timed": False}, 1200
	else:
		sys.exit("NSIGHT: %s is no view of `list`; a view of your own needs --project, --ready and --args" % args.view)
	view["exe"], view["folder"] = os.path.abspath(args.exe), os.path.abspath(view["folder"])
	frames = args.frames or frames
	ngfx = args.ngfx or (sorted(glob.glob("C:/Program Files/NVIDIA Corporation/Nsight Graphics*/host/*/ngfx.exe")) or [""])[-1]
	for path in (ngfx, view["exe"], os.path.join(view["folder"], "project.godot")):
		if not os.path.isfile(path):
			sys.exit("NSIGHT: not there: %s" % (path or "ngfx.exe (--ngfx)"))
	running = editors(view["exe"])
	if running:
		sys.exit("NSIGHT: this editor is running already (%s); close it first" % running)

	settings = {}
	for text in args.setting:
		name, _, value = text.partition("=")
		settings[name] = json.loads(value)
	override = os.path.join(view["folder"], "override.cfg")
	if not settings: # An override.cfg of the project's own may stay.
		return captures(args, view, ngfx, frames, settings)
	write_override(override, settings)
	try:
		return captures(args, view, ngfx, frames, settings)
	finally:
		write_override(override, {})


def captures(args, view, ngfx, frames, settings):
	out = os.path.join(os.path.abspath(args.out), "%s_%s%s" % (args.view, args.kind, "_" + args.name if args.name else ""))
	result = {"view": args.view, "kind": args.kind, "settings": settings}
	why, result["clock_before_mhz"] = plain_launch(view, out + "_plain", args.limit, args.kind == "shaders")
	print("NSIGHT %s: without Nsight %s, clock %d MHz" % (args.view, why or "ok", result["clock_before_mhz"]), flush=True)
	if not why:
		for wait in (frames, frames * 3):
			if os.path.isdir(out):
				os.rename(out, "%s_old%d" % (out, int(time.time())))
			why = capture(view, args.kind, ngfx, out, wait, args.limit, args.architecture)
			if not why.startswith("TOO EARLY"):
				break
		if why:
			_, after = plain_launch(view, out + "_plain", args.limit, False)
			result["clock_after_mhz"] = after
			if after and after < 0.93 * result["clock_before_mhz"]:
				why += "; CLOCK LEFT LOW: %d MHz before, %d after. Time nothing until it is back" % (result["clock_before_mhz"], after)
	result["result"] = why or "captured"
	print("NSIGHT %s %s: %s" % (args.view, args.kind, result["result"]), flush=True)
	with open(out + ".json", "w") as f:
		json.dump(result, f, indent=1)
	if not why:
		table(out)
	return 1 if why else 0


# Column names hold more than one spelling of a metric: single pass and multi-pass captures differ. The first that is there counts.
UNITS = {"SM": ["sm__throughput"], "L1TEX": ["l1tex__throughput"], "L2": ["lts__throughput"], "VRAM": ["dramc__throughput"], "PCIe": ["pcie__throughput"],
	"VAF": ["vaf__throughput"], "PDA": ["pda__throughput"], "PES": ["pes__throughput"], "RASTER": ["raster__throughput"], "PROP": ["prop__throughput"],
	"ZROP": ["zrop__throughput"], "CROP": ["crop__throughput"]}
# "none" is a thread that ran an instruction ("selected") or could have ("not_selected").
WAITS = {"code": ["no_instruction"], "rays": ["long_scoreboard_pipe_rtcore"], "memory": ["long_scoreboard_pipe_l1tex"], "maths": ["math_pipe_throttle"],
	"fixed": ["wait"], "barrier": ["barrier"], "none": ["selected", "not_selected"]}
STATE = {"vtg": ["warps_active_shader_vtg"], "ps": ["warps_active_shader_ps"], "cs": ["warps_active_shader_cs"],
	"lanes": ["thread_inst_executed_per_inst_executed"], "rt": ["rtcore__cycles_executed"], "code_l2": ["throughput_srcunit_gcc"],
	"reg3d": ["rf_registers_allocated_shader_3d"], "regcs": ["rf_registers_allocated_shader_cs"], "wfi": ["stalled_cmd_wfi"]}


def rows(path):
	return [line.split("\t") for line in read(path).splitlines() if line.strip()]


def number(text):
	try:
		return float(text)
	except ValueError:
		return 0.0


def column(head, names):
	for name in names:
		for i, title in enumerate(head):
			if name in title and "pct" in title.split(name, 1)[1]:
				return i
	return -1


def sums(head, names):
	return next((i for name in names for i, title in enumerate(head) if title.endswith(name + ".sum")), -1)


def wait_columns(head):
	"""{reason: column} of every "warps_issue_stalled_<reason>": together they are where a resident thread's time goes."""
	found = {}
	for i, title in enumerate(head):
		reason = re.search(r"warps_issue_stalled_(\w+)\..*pct", title)
		if reason:
			found.setdefault(reason.group(1), i)
	return found


def table(root):
	"""Prints the tables of every export under root; returns how many there were."""
	found = 0
	for folder, _, files in sorted(os.walk(root)):
		if not {"GPUTRACE_REGIMES.xls", "D3DPERF_EVENTS.xls"} <= set(files):
			continue
		found += 1
		events, metrics = rows(os.path.join(folder, "D3DPERF_EVENTS.xls"))[1:], rows(os.path.join(folder, "GPUTRACE_REGIMES.xls"))
		head, metrics = metrics[0], metrics[1:]
		info = dict(line[:2] for line in rows(os.path.join(folder, "REPRO_INFO.xls")) if len(line) > 1)
		print("\n## %s\n%s, clocks: %s, metric set: %s, multi-pass: %s, shader profiler: %s" % (os.path.relpath(folder, root), info.get("Device Name", "?"), info.get("GPU Clocks", "?"),
				info.get("Metric Set", "?"), info.get("Multi-Pass Metrics", "?"), info.get("Real-Time Shader Profiler", "?")))
		if len(events) != len(metrics):
			print("WARNING: %d timed ranges, %d metric rows: matched by order, do not trust the lower rows" % (len(events), len(metrics)))
		columns = {k: column(head, v) for k, v in {**UNITS, **STATE}.items()}
		reasons = wait_columns(head)
		ran, written = sums(head, ["sm__inst_executed_realtime", "smsp__inst_executed"]), [sums(head, ["prop__prop2crop_pixels_realtime"]), sums(head, ["prop__prop2zrop_pixels_op_passed_realtime"])]
		passes = []
		for event, metric in zip(events, metrics):
			value = {k: number(metric[c]) if 0 <= c < len(metric) else 0.0 for k, c in columns.items()}
			# Of every stage, for each 32 pixels written: colour, or depth in a pass without colour.
			pixels = max(number(metric[c]) if 0 <= c < len(metric) else 0.0 for c in written)
			value["ran"] = "%.0f" % (number(metric[ran]) * 32 / pixels) if pixels >= 10000 and 0 <= ran < len(metric) and value["cs"] < value["vtg"] + value["ps"] else "-"
			value["waits"] = {k: number(metric[c]) for k, c in reasons.items() if c < len(metric)}
			passes.append((number(event[1]), event[0].strip(), value))
		passes.sort(key=lambda p: -p[0])
		print("%8s  %-56s %s" % ("ms", "pass (async passes overlap)", "busiest units, % of their peak"))
		for ms, name, v in passes[:16]:
			top = sorted(((v[u], u) for u in UNITS), reverse=True)[:3]
			print("%8.2f  %-56s %s%s" % (ms, name[:56], ", ".join("%s %.0f" % (u, x) for x, u in top), ", waits for other passes %.0f" % v["wfi"] if v["wfi"] >= 30 else ""))
		print("%8s  %-56s %s" % ("ms", "threads of the slowest shader passes", "seats filled of 48 (vertex + pixel + compute) | share of their time waiting for: %s | lanes | registers | ray units | code in L2 | instructions a pixel group" % ", ".join(WAITS)))
		for ms, name, v in passes[:40]:
			active = v["vtg"] + v["ps"] + v["cs"]
			known = sum(v["waits"].values())
			if ms < 0.3 or active < 3 or known <= 0:
				continue
			# Multi-pass captures leave out the ray waits and the running threads, so shares of theirs would be too high.
			waits = ", ".join("%s %.0f" % (k, 100 * sum(v["waits"].get(n, 0.0) for n in names) / known) for k, names in WAITS.items()) if "selected" in reasons else "see --kind shaders"
			registers = "%.0f" % max(v["reg3d"], v["regcs"]) if columns["reg3d"] >= 0 or columns["regcs"] >= 0 else "?"
			print("%8.2f  %-56s %4.1f (%.1f + %.1f + %.1f) | %s | %.0f | %s | %.0f | %.0f | %s" % (ms, name[:56], active * 0.48, v["vtg"] * 0.48, v["ps"] * 0.48, v["cs"] * 0.48, waits,
					v["lanes"], registers, v["rt"], v["code_l2"], v["ran"]))
	print("\n%d exports" % found)
	return found


class Mcp:
	"""ngfx-mcp over its standard streams, one JSON line each way. It speaks protocol 2026-07-28, which has no "initialize": every request names the protocol."""

	META = {"io.modelcontextprotocol/protocolVersion": "2026-07-28", "io.modelcontextprotocol/clientInfo": {"name": "nsight.py", "version": "1"},
		"io.modelcontextprotocol/clientCapabilities": {}}

	def __init__(self, command, log):
		self.process = subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=log)
		self.count = 0

	def request(self, method, params, limit_s=1800):
		self.count += 1
		line = json.dumps({"jsonrpc": "2.0", "id": self.count, "method": method, "params": {**params, "_meta": self.META}})
		watchdog = threading.Timer(limit_s, self.process.kill) # Ends the read below.
		watchdog.start()
		try:
			self.process.stdin.write(line.encode() + b"\n")
			self.process.stdin.flush()
			for answer in self.process.stdout:
				try:
					answer = json.loads(answer)
				except ValueError:
					continue
				if answer.get("id") == self.count:
					if "error" in answer or answer["result"].get("isError"):
						raise RuntimeError("%s: %s" % (method, json.dumps(answer)[:400]))
					return answer["result"]
		finally:
			watchdog.cancel()
		raise RuntimeError("ngfx-mcp ended without an answer to %s" % method)

	def call(self, tool, **arguments):
		return json.loads(self.request("tools/call", {"name": tool, "arguments": arguments})["content"][0]["text"])


def shader_samples(mcp, trace, out):
	"""Writes shader_pipelines.csv and hotspots.csv of one capture and prints the start of the first."""
	where = {"trace_id": mcp.call("gpu_trace.open_trace", path=os.path.abspath(trace))["trace_id"], "device_index": 0}

	def catalog(query):
		return mcp.call("gpu_trace.get_shader_catalog", query=query, limit=10000, **where)["records"]

	def profile(**query):
		return mcp.call("gpu_trace.get_shader_profile", **query, **where)

	reasons = {r.get("type_index", i): r["name"] for i, r in enumerate(catalog("stall_reason_types"))}

	def samples(performance):
		top = sorted(performance.get("stall_reasons") or [], key=lambda r: -r["percent_of_scope"])[:4]
		return [performance.get("sample_count", 0), round(performance.get("percent_of_total") or 0.0, 3), "; ".join("%s %.0f%%" % (reasons.get(r["type_index"], "?"), r["percent_of_scope"]) for r in top)]

	shaders = {r["shader_index"]: [r["shader_index"], r["name"], r["type"], r["main_filename"]] for r in catalog("shaders")}
	lines = [shaders[i] + samples(profile(query="performance", kind="shader", shader_index=i)["performance"]) for i in shaders]
	lines.append(["", "(unattributed)", "", ""] + samples(profile(query="performance", kind="unattributed")["performance"]))
	lines.sort(key=lambda line: -line[4])
	with open(os.path.join(out, "shader_pipelines.csv"), "w", newline="", encoding="utf-8") as f:
		csv.writer(f).writerows([["shader_index", "shader", "stage", "file", "samples", "percent_of_frame", "waits"]] + lines)
	# The frame's hottest lines, then those of the busiest shaders with source, one by one: a frame's list is shared by all its passes.
	lists = [("frame", profile(query="hotspots_global", limit=500, include_source_line_text=True)["records"])]
	for line in [line for line in lines if line[3] and line[4]][:6]:
		lists.append(("shader %d" % line[0], profile(query="hotspots_shader", shader_index=line[0], limit=200, include_source_line_text=True)["records"]))
	with open(os.path.join(out, "hotspots.csv"), "w", newline="", encoding="utf-8") as f:
		writer = csv.writer(f)
		writer.writerow(["list", "shader_index", "shader", "stage", "file", "function", "line", "source", "samples", "percent_of_frame", "waits"])
		for name, records in lists:
			for r in records:
				place = r.get("source_location") or {}
				index = r.get("shader_index", int(name.split()[1]) if name != "frame" else "")
				writer.writerow([name] + shaders.get(index, [index, "?", "?", "?"]) + ["; ".join(scope["name"] for scope in r.get("function_scopes") or []),
						place.get("line_number") or place.get("line"), (r.get("source_line_text") or "").strip()[:160]] + samples(r["performance"]))
	print("\n## %s\n%8s  %-44s %s" % (out, "% frame", "shader", "waits"))
	for line in lines[:12]:
		print("%8.2f  %-44s %s" % (line[5], " ".join(str(part) for part in line[1:4] if part)[:44], line[6]))


def run_shaders(args):
	mcp_exe = args.ngfx_mcp or (sorted(glob.glob("C:/Program Files/NVIDIA Corporation/Nsight Graphics*/host/*/ngfx-mcp.exe")) or [""])[-1]
	if not os.path.isfile(mcp_exe):
		sys.exit("NSIGHT: not there: %s" % (mcp_exe or "ngfx-mcp.exe (--ngfx-mcp)"))
	traces = sorted(glob.glob(os.path.join(args.root, "**", "*.ngfx-gputrace"), recursive=True))
	failed = read_out = 0
	with open(os.path.join(args.root, "ngfx-mcp.log"), "wb") as log:
		for trace in traces:
			info = "".join(read(p) for p in glob.glob(os.path.join(glob.escape(os.path.dirname(trace)), "**", "REPRO_INFO.xls"), recursive=True))
			if info and not re.search(r"Real-Time Shader Profiler\s+Enabled", info):
				print("\n## %s\nskipped: taken without the shader profiler" % trace)
				continue
			mcp = Mcp([mcp_exe, "--transport", "stdio", "--profile", "native", "--tool-discovery", "flat-compact", "--log-level", "warning"], log)
			try:
				mcp.request("server/discover", {})
				shader_samples(mcp, trace, os.path.dirname(trace))
				read_out += 1
			except (RuntimeError, OSError, LookupError, TypeError, ValueError) as error:
				failed += 1
				print("\n## %s\nno shader samples: %s: %s" % (trace, type(error).__name__, error))
			finally:
				mcp.process.kill()
				mcp.process.wait()
	print("\n%d captures read, %d failed, %d skipped" % (read_out, failed, len(traces) - read_out - failed))
	return 1 if failed or not read_out else 0


def main():
	parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
	command = parser.add_subparsers(dest="command", required=True)
	command.add_parser("list")
	c = command.add_parser("capture")
	c.add_argument("view")
	c.add_argument("--kind", choices=sorted(KINDS), required=True)
	c.add_argument("--exe", required=True, help="the editor (Windows: its .console.exe)")
	c.add_argument("--repo", default=".", help="the checkout the build came from, for the views of `list`")
	c.add_argument("--project", default="", help="a view of your own: its project folder")
	c.add_argument("--ready", default="", help="a view of your own: the text its log prints once the view is drawing")
	c.add_argument("--args", default="", help="a view of your own: the engine's and the scene's arguments; the view must keep drawing")
	c.add_argument("--setting", action="append", default=[], metavar="NAME=VALUE", help="a project setting from the start, may be given more than once")
	c.add_argument("--name", default="", help="ends the output folder's name, to keep two captures of one view apart")
	c.add_argument("--frames", type=int, default=0, help="frames before the capture")
	c.add_argument("--limit", type=int, default=1800, help="seconds before a launch is stopped")
	c.add_argument("--architecture", default="Ada")
	c.add_argument("--ngfx", default="")
	c.add_argument("--out", required=True)
	t = command.add_parser("table")
	t.add_argument("root")
	s = command.add_parser("shaders")
	s.add_argument("root")
	s.add_argument("--ngfx-mcp", default="")
	args = parser.parse_args()
	if args.command == "list":
		for name, (folder, line, _) in VIEWS.items():
			print("%-14s %s  %s" % (name, folder, line.split(" -- ", 1)[1]))
		print("kinds: " + ", ".join(sorted(KINDS)))
		return 0
	if args.command == "table":
		return 0 if table(args.root) else 1
	if args.command == "shaders":
		return run_shaders(args)
	return run_capture(args)


sys.exit(main())
