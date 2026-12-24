#!/usr/bin/env python3
"""Draws the Mobile renderer's benches with the engine's Metal driver (.github/workflows/phone-test-mac.yml).

phone_test_mac.py ENGINE OUT_DIR

Each group of shots is one launch, so a crash loses only its own. Fails when a launch crashes, hangs, never says that it is
done, does not draw with Metal, or prints a shader or rendering error. Pictures are small, since the virtual graphics card
of GitHub's Macs gives up on a command buffer that takes seconds. Not through MoltenVK: on that card it refuses drawing
with no attachments, leaves meshes out and hangs, none of which it does on a real Mac.
Compare the stills with a desktop's by tools/mobile_smoke_compare.py.
"""

import os
import re
import shutil
import subprocess
import sys

ERRORS = re.compile(
    r"SCRIPT ERROR|Error compiling|failed to compile|Uniform set|is not compatible|never supplied|Program crashed"
    r"|ERROR: .*(pipeline|shader|uniform|binding|framebuffer)"
)
SMOKE = [
    "lit,far,fog", "mist", "msaa,ssao,glass", "screen,glow,fxaa", "smaa", "dof,effect", "cutout,hole,fading", "ranges",
    "lens,night", "skyfog,skybake",
]  # fmt: skip
MATERIALS = [
    "base,aniso,rim,backlight,coat,normal,height,detail", "burley,wrap,toon,triplanar,ao,emission,vertex_lit",
    "transmit,skin", "soft,area,projector,sun_projector,decal,proximity", "clouds,refraction,alpha,hash,shadow_only",
    "fog,height_fog,adjust,agx,glow", "blur,blur_skin,blur_msaa,blur_screen,blur_fog",
]  # fmt: skip
SUBJECTS = ["hair", "strands", "impostor", "clear", "haze"]


def launches(out):
    for shots in SMOKE:
        yield "smoke_" + shots.split(",")[0], "mobile_smoke", "160x90", "MOBILE_SMOKE done", [
            "--shots=" + shots, f"--out={out}/smoke"]  # fmt: skip
    with open("docs/bench/material_parity/main.gd", encoding="utf-8") as f:
        known = f.read()
    for shots in MATERIALS:
        if f'"{shots.split(",")[0]}"' in known:
            yield "mat_" + shots.split(",")[0], "material_parity", "240x136", "MATERIALS done", [
                "--shots=" + shots, f"--out={out}/mat"]  # fmt: skip
    for subject in SUBJECTS:
        yield "parity_" + subject, "mobile_parity", "160x90", "MOBILE_PARITY done err=0", [
            "--subject=" + subject, f"--out={out}/parity_{subject}.png"]  # fmt: skip


def main():
    engine, out = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    os.makedirs(out, exist_ok=True)
    benches = os.path.join(out, "..", "phone_test_mac_benches")
    shutil.copytree("docs/bench/mobile_smoke", benches + "/mobile_smoke", dirs_exist_ok=True)
    shutil.copytree("docs/bench/material_parity", benches + "/material_parity", dirs_exist_ok=True)
    shutil.copytree("docs/bench/mobile_parity", benches + "/mobile_parity", dirs_exist_ok=True)
    failed = []
    for name, bench, size, done, args in launches(out):
        command = [engine, "--path", f"{benches}/{bench}", "--rendering-driver", "metal", "--rendering-method", "mobile",
            "--audio-driver", "Dummy", "--resolution", size, "--fixed-fps", "30", "--", *args]  # fmt: skip
        with open(f"{out}/{name}.log", "w+", encoding="utf-8", errors="replace") as log:
            try:
                code = subprocess.run(command, stdout=log, stderr=subprocess.STDOUT, timeout=600).returncode
            except subprocess.TimeoutExpired:
                code = "timeout"
            log.seek(0)
            text = log.read()
        errors = [line for line in text.splitlines() if ERRORS.search(line)]
        ok = code == 0 and not errors and done in text and "Metal" in text
        print(f"{'PASS' if ok else 'FAIL'} {name} exit={code}", flush=True)
        if not ok:
            failed.append(name)
            print("\n".join(errors[:12]) or text[-3000:], flush=True)
    print("PHONE_TEST_MAC", "FAIL " + " ".join(failed) if failed else "PASS")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
