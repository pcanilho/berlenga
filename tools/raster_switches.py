#!/usr/bin/env python3
"""Draw docs/bench/raster_switches once as it is and once per switched speed-up, and compare the pictures.

A speed-up must not change the picture. Each switch is flipped from its default in an override.cfg, in a launch of its
own; the stills are compared with the plain run's, and the plain run with a second one for the noise between launches.

    tools/raster_switches.py --godot BIN [--out DIR] [--jobs N] [--only NAME,NAME] [--min DB]
        [--most-depth-time N] [-- bench options]
"""

import argparse
import concurrent.futures
import os
import re
import shutil
import signal
import subprocess
import sys
import time

import numpy as np
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SUN = "lights_and_shadows/directional_shadow/"
LAMP = "lights_and_shadows/positional_shadow/"
GPU = "gpu_driven/"

# Name: the settings to flip, as (setting under rendering/, value).
SWITCHES = {
    "visibility_resolve": [("forward_clustered/visibility_resolve", "true")],
    "visibility_resolve_multimesh": [("forward_clustered/visibility_resolve", "true"), ("forward_clustered/visibility_resolve_multimesh", "true")],
    "prepass_compute_raster": [("forward_clustered/visibility_resolve", "true"), ("forward_clustered/visibility_resolve_multimesh", "true"), (GPU + "prepass_compute_raster", "true")],
    "software_raster": [(GPU + "software_raster", "true")],
    "resolve_and_software": [("forward_clustered/visibility_resolve", "true"), (GPU + "software_raster", "true")],
    "clusters": [(GPU + "cluster_culling", "false")],
    "cluster_batch": [(GPU + "cluster_culling_batched", "false")],
    "multimesh_culling": [(GPU + "multimesh_culling", "false")],
    "joined_draws": [(GPU + "multimesh_joined_draws", "false")],
    "occlusion": [(GPU + "occlusion_culling", "false")],
    "color_occlusion": [(GPU + "color_pass_occlusion", "false")],
    "prepass_occlusion": [(GPU + "prepass_occlusion", "false")],
    "record_filter": [(GPU + "visible_record_filter", "false")],
    "instance_state": [(GPU + "instance_state", "false")],
    "prepass_motion": [(GPU + "prepass_motion_vectors", "false")],
    "color_motion": [(GPU + "color_pass_motion_vectors", "false")],
    "receiver_mask": [(GPU + "shadow_receiver_mask", "false")],
    "shadow_thinning": [(GPU + "shadow_thinning", "false")],
    "sun_cache": [(SUN + "near_cascades_cached", "false"), (SUN + "far_cascades_cached", "false")],
    "far_cascades_rate": [(SUN + "far_cascades_every_other_frame", "false")],
    "single_pass": [(SUN + "single_pass_cascades", "false")],
    "hidden_casters": [(SUN + "cull_hidden_casters", "false")],
    "caster_culling": [("lights_and_shadows/tighter_shadow_caster_culling", "false")],
    "contact_shadows": [(SUN + "screen_space_shadows", "false")],
    "lamp_rate": [(LAMP + "moving_caster_update", "0")],
    "rigid_reuse": [(LAMP + "rigid_motion_reuse", "false")],
}
# What a switch needs in its launch's environment: a CPU device rasterizes in compute only when told to.
ENVIRONMENT = {"prepass_compute_raster": {"BERLENGA_COMPUTE_RASTER": "2"}}
NOISE = re.compile(r"ALSA|audio|leaked|still in use at exit", re.IGNORECASE)


def launch(name, settings, args):
    project = os.path.join(args.out, "projects", name)
    shutil.rmtree(project, ignore_errors=True)
    shutil.copytree(os.path.join(ROOT, "docs/bench/raster_switches"), project)
    with open(os.path.join(project, "override.cfg"), "w", encoding="utf-8") as f:
        f.write("[rendering]\n" + "".join(f"{key}={value}\n" for key, value in settings))
    command = [args.godot, "--audio-driver", "Dummy", "--path", project, "--rendering-driver", "vulkan"]
    command += ["--rendering-method", "forward_plus", "--resolution", args.resolution, "--fixed-fps", "30"]
    command += ["--gpu-profile", "--"] if args.most_depth_time else ["--"]
    command += [*args.bench, "--out=" + os.path.join(args.out, name)]
    if not os.environ.get("DISPLAY"):
        command = ["xvfb-run", "-a", *command]
    env = dict(os.environ, XDG_DATA_HOME=os.path.join(args.out, "data", name), **ENVIRONMENT.get(name, {}))
    log_path = os.path.join(args.out, name + ".log")
    with open(log_path, "wb") as f:
        # A session of its own: past the time limit the bench goes too, not only the xvfb-run around it.
        run = subprocess.Popen(command, env=env, stdout=f, stderr=subprocess.STDOUT, start_new_session=True)
        code, end = None, time.monotonic() + args.timeout
        while code is None:
            try:
                code = run.wait(2)
            except subprocess.TimeoutExpired:
                with open(log_path, encoding="utf-8", errors="replace") as so_far:
                    unloaded = "Failed to load script" in so_far.read()  # The window would stay open to the time limit.
                if unloaded or time.monotonic() > end:
                    os.killpg(run.pid, signal.SIGKILL)
                    run.wait()
                    code = "a script that does not load" if unloaded else "a timeout"
    with open(log_path, encoding="utf-8", errors="replace") as f:
        log = f.read()
    errors = [line for line in log.splitlines() if "ERROR" in line and not NOISE.search(line)]
    if code != 0 or "RASTER_SWITCHES done" not in log:
        errors.insert(0, f"the bench ended with {code}")
    return errors


def depth_pass_ms(name, args):
    """The depth prepass's median time in a launch with --gpu-profile, the first frames (pipelines still compile) left out."""
    with open(os.path.join(args.out, name + ".log"), encoding="utf-8", errors="replace") as f:
        times = [float(ms) for ms in re.findall(r"-Render Depth Pre-Pass: *([\d.]+)ms", f.read())][5:]
    return float(np.median(times)) if times else 0.0


def compare(a, b):
    a = np.asarray(Image.open(a).convert("RGB"), dtype=np.float32)
    b = np.asarray(Image.open(b).convert("RGB"), dtype=np.float32)
    d = np.abs(a - b).max(axis=2)
    mse = float(np.mean((a - b) ** 2))
    return (99.0 if mse == 0 else 10 * np.log10(255**2 / mse)), float((d > 16).mean() * 100)


def main():
    argv, bench = sys.argv[1:], []
    if "--" in argv:
        argv, bench = argv[: argv.index("--")], argv[argv.index("--") + 1 :]
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--godot", required=True)
    parser.add_argument("--out", default="raster_switches_out")
    parser.add_argument("--jobs", type=int, default=2)
    parser.add_argument("--only", default="")
    parser.add_argument("--min", type=float, default=0.0, help="fail under this PSNR")
    parser.add_argument(
        "--most-depth-time",
        type=float,
        default=0.0,
        help="fail when one launch's depth prepass takes this many times as long as another's",
    )
    parser.add_argument("--resolution", default="480x270")
    parser.add_argument("--timeout", type=int, default=900)
    args = parser.parse_args(argv)
    args.bench, args.out, args.godot = bench, os.path.abspath(args.out), os.path.abspath(args.godot)
    os.makedirs(args.out, exist_ok=True)

    names = [n for n in args.only.split(",") if n] or list(SWITCHES)
    runs = {"plain": [], "plain_again": [], **{n: SWITCHES[n] for n in names}}
    shots = next((a.split("=")[1] for a in bench if a.startswith("--shots=")), "20,40,60").split(",")
    failed, depth_ms = False, {}
    with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
        jobs = {name: pool.submit(launch, name, settings, args) for name, settings in runs.items()}
        for name, job in jobs.items():
            errors = job.result()
            line = f"{name:22}"
            if name != "plain":
                for shot in shots:
                    files = [os.path.join(args.out, f"{n}_{shot}.png") for n in ("plain", name)]
                    if all(map(os.path.exists, files)):
                        psnr, share = compare(*files)
                        line += f"  {shot}: {psnr:5.1f} dB {share:5.2f}%"
                        failed |= psnr < args.min
                    else:
                        line += f"  {shot}: missing"
                        failed = True
            failed |= bool(errors)
            if args.most_depth_time:
                depth_ms[name] = depth_pass_ms(name, args)
                line += f"  depth pass {depth_ms[name]:.1f} ms"
            print(line + (f"  {len(errors)} errors: {errors[0][:140]}" if errors else ""), flush=True)
    if args.most_depth_time and (min(depth_ms.values()) <= 0.0 or max(depth_ms.values()) > args.most_depth_time * min(depth_ms.values())):
        print(f"the depth prepass takes over {args.most_depth_time:g} times as long in one launch as in another, or was not timed")
        failed = True
    return int(failed)


if __name__ == "__main__":
    sys.exit(main())
