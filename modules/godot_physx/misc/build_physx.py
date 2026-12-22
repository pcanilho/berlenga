#!/usr/bin/env python3
"""Build the PhysX 5 SDK for linking into the godot_physx module.

The module links against a PhysX SDK built out of tree with the static CRT.
This script clones NVIDIA's PhysX repository at a pinned revision, drops in a
build preset tuned to match Godot, runs PhysX's own project generation and
CMake build, and prints the path to pass to scons as physx_sdk=.

    python modules/godot_physx/misc/build_physx.py [--gpu] [--blast] [--flow]
    scons platform=windows target=editor physx_sdk=<printed path> [physx_gpu=yes] [blast_sdk=<printed path>] [flow_sdk=<printed path>]

The GPU build also needs the CUDA Toolkit (CUDA_PATH set or nvcc on PATH).
SCsub copies the GPU library next to the Godot binary for you.

--blast additionally builds the Blast SDK (runtime mesh fracture/destruction,
NvBlast + extensions, backing PhysXDestructible3D and its in-editor fracture
dialog) from this same checkout's blast/ subdirectory -- it's version-locked
to the same NVIDIA-Omniverse/PhysX release train as PhysX itself, so no
separate clone or ref pin is needed. SCsub copies its libraries next to the
Godot binary too.

--flow additionally builds NVIDIA Flow (sparse-grid smoke / fire / dust,
backing PhysXFlow3D) from the same checkout's flow/ subdirectory, with its own
build.bat / build.sh. flow_sdk= is that flow/ directory itself. Nothing is
linked -- nvflow / nvflowext are loaded at run time, and SCsub copies both
next to the Godot binary.

The last thing printed is the scons command for everything built.

Run this script on the machine you're building the module for -- --platform
defaults to the host OS (windows / linuxbsd).

--platform android / ios cross-builds the CPU-only static SDK for arm64 phones
(see docs/ideas/physx-mobile.md). NVIDIA ships no Android or iOS presets for
PhysX 5, so this drives the SDK's Linux CMake files directly with the Android
NDK toolchain (ANDROID_NDK_ROOT, or ANDROID_HOME/ndk/<version Godot asks for>)
or Xcode's iOS SDK (on a Mac). --blast then builds Blast's four libraries as
static archives with build_blast_plain.py, and --flow builds Flow as one static
archive with build_flow_plain.py (shader headers from a Linux Flow build, see
--flow-generated). --gpu is desktop only.

    python modules/godot_physx/misc/build_physx.py --platform android --blast
    scons platform=android arch=arm64 target=template_release physx_sdk=<printed> blast_sdk=<printed>
"""

import argparse
import os
import platform
import shutil
import subprocess
import sys

# Pinned so a given godot_physx revision always builds against the same SDK.
PHYSX_REPO = "https://github.com/NVIDIA-Omniverse/PhysX.git"
PHYSX_REF = "ovphysx-0.5.11"  # PhysX SDK 5.10.0

HERE = os.path.dirname(os.path.abspath(__file__))
PRESET_DIR = os.path.join(HERE, "physx_presets")
PATCH_DIR = os.path.join(HERE, "physx_patches")


def run(cmd, cwd):
    print("+ " + " ".join(cmd) + "  (in %s)" % cwd)
    subprocess.check_call(cmd, cwd=cwd)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--gpu", action="store_true", help="also build the CUDA GPU projects (needs the CUDA Toolkit)")
    ap.add_argument(
        "--blast",
        action="store_true",
        help="also build the Blast SDK (NvBlast + extensions) from this same checkout's blast/ subdirectory",
    )
    ap.add_argument(
        "--blast-optional",
        action="store_true",
        help="with --blast: if Blast fails to build, carry on without it (the module then builds with no Blast support)",
    )
    ap.add_argument(
        "--flow",
        action="store_true",
        help="also build NVIDIA Flow (nvflow + nvflowext) from this same checkout's flow/ subdirectory",
    )
    ap.add_argument(
        "--flow-generated",
        metavar="DIR",
        help="with --platform android|ios --flow: Flow's generated shader headers (flow/_generated/<host>/release) "
        "from a Windows or Linux build; default: build them here with flow/build.sh (Linux hosts only)",
    )
    ap.add_argument(
        "--platform",
        choices=["windows", "linuxbsd", "android", "ios"],
        default="windows" if os.name == "nt" else "linuxbsd",
        help="target platform / scons platform= value (default: autodetected from the host)",
    )
    ap.add_argument(
        "--src",
        metavar="DIR",
        help="PhysX checkout to build in; cloned here if absent (default: a 'physx-sdk' directory beside the Godot repo)",
    )
    ap.add_argument("--ref", default=PHYSX_REF, help="git ref to check out when cloning (default: %(default)s)")
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 4, help="parallel build jobs")
    ap.add_argument("--config", default="release", choices=["release", "checked", "profile", "debug"])
    args = ap.parse_args()

    mobile = args.platform in ("android", "ios")
    if mobile and args.gpu:
        sys.exit("--gpu is desktop only (CUDA); Android and iOS are CPU only")

    if mobile:
        preset_base = args.platform + "-arm64-godot"
        preset_file = None
    elif args.platform == "windows":
        preset_base = "vc17win64-godot"
    elif platform.machine() == "aarch64":
        preset_base = "linux-aarch64-godot"
    else:
        preset_base = "linux64-godot"
    preset = preset_base + "-gpu" if args.gpu else preset_base
    if not mobile:
        preset_file = os.path.join(PRESET_DIR, preset + ".xml")
        if not os.path.isfile(preset_file):
            sys.exit("missing preset: " + preset_file)
    if args.gpu and not (os.environ.get("CUDA_PATH") or shutil.which("nvcc")):
        sys.exit("--gpu needs the CUDA Toolkit (set CUDA_PATH or put nvcc on PATH)")

    # Locate / create the PhysX source tree.
    src = args.src
    if not src:
        # Beside the Godot repo, not inside it -- SDK source is not part of the tree.
        repo_root = os.path.abspath(os.path.join(HERE, "..", "..", ".."))
        src = os.path.join(os.path.dirname(repo_root), "physx-sdk")
    src = os.path.abspath(src)

    if not os.path.isdir(os.path.join(src, ".git")):
        os.makedirs(os.path.dirname(src), exist_ok=True)
        run(["git", "clone", "--depth", "1", "--branch", args.ref, PHYSX_REPO, src], cwd=os.path.dirname(src) or ".")
    else:
        print("using existing PhysX checkout: " + src)

    physx = os.path.join(src, "physx")
    if not os.path.isdir(physx):
        sys.exit("no physx/ directory in " + src)

    # Apply bundled patches (fixes not yet in the pinned PhysX ref). Each is a
    # -p1 diff rooted at the checkout; skipped cleanly if already applied.
    if os.path.isdir(PATCH_DIR):
        for name in sorted(f for f in os.listdir(PATCH_DIR) if f.endswith(".patch")):
            patch = os.path.join(PATCH_DIR, name)
            if (
                subprocess.call(["git", "apply", "--reverse", "--check", patch], cwd=src, stderr=subprocess.DEVNULL)
                == 0
            ):
                print("patch already applied: " + name)
                continue
            if subprocess.call(["git", "apply", "--check", patch], cwd=src, stderr=subprocess.DEVNULL) != 0:
                sys.exit("bundled patch does not apply (wrong PhysX ref?): " + name)
            run(["git", "apply", patch], cwd=src)
            print("applied patch: " + name)

    if mobile:
        build_mobile(args, src, physx, preset)
        return

    # Install the Godot-tuned preset.
    shutil.copy2(preset_file, os.path.join(physx, "buildtools", "presets", "public", preset + ".xml"))

    is_windows = os.name == "nt"
    gen = "generate_projects.bat" if is_windows else "generate_projects.sh"
    gen_path = os.path.join(physx, gen)
    run([gen_path, preset] if is_windows else ["bash", gen_path, preset], cwd=physx)

    # Visual Studio is a multi-config generator (one build dir, config picked at
    # build time); on Linux PhysX generates one Makefile build dir per config.
    build_dir = os.path.join(physx, "compiler", preset if is_windows else preset + "-" + args.config)
    if not os.path.isdir(build_dir):
        sys.exit("project generation did not produce " + build_dir)
    run(
        ["cmake", "--build", build_dir, "--config", args.config, "--target", "install", "--parallel", str(args.jobs)],
        cwd=physx,
    )

    sdk = os.path.join(physx, "install", preset, "PhysX")
    if not os.path.isdir(os.path.join(sdk, "include")):
        sys.exit("build finished but no SDK at " + sdk)

    # Extra scons options from each optional SDK, printed as one command at the end.
    scons_args = ["physx_sdk=" + sdk.replace("\\", "/")]
    if args.gpu:
        scons_args.append("physx_gpu=yes")

    print()
    print("PhysX SDK ready:")
    print("    " + sdk)
    if args.gpu:
        print()
        print(
            "SCsub copies %s next to the Godot binary, nothing else to do."
            % ("PhysXGpu_64.dll" if args.platform == "windows" else "libPhysXGpu_64.so")
        )

    if args.blast:
        # Blast lives in the SAME checkout as PhysX (NVIDIA-Omniverse/PhysX's
        # own blast/ subdirectory), version-locked to the same release train --
        # no separate clone or ref to manage. It has its own build system
        # (premake5 via a bundled `repo` tool), independent of PhysX's CMake
        # build above, and always builds its "release" config by default (no
        # attempt is made to map PhysX's release/checked/profile/debug config
        # enum onto Blast's own, simpler config flag).
        blast_dir = os.path.join(src, "blast")
        if not os.path.isdir(blast_dir):
            sys.exit("--blast needs a blast/ directory in the checkout at " + src)
        blast_script = os.path.join(blast_dir, "build.bat" if is_windows else "build.sh")
        if not os.path.isfile(blast_script):
            sys.exit("no Blast build script at " + blast_script)
        blast_ok = True
        blast_platform = "windows-x86_64" if is_windows else "linux-" + platform.machine()
        blast_sdk = os.path.join(blast_dir, "_build", blast_platform, "release", "blast-sdk")
        if not is_windows and platform.machine() == "aarch64":
            # NVIDIA's Blast tooling pulls host packages that don't exist for arm64:
            # build the four libraries the module links with the system compiler.
            plain = [sys.executable, os.path.join(HERE, "build_blast_plain.py"), blast_dir, blast_sdk, "--jobs", str(args.jobs)]
            if args.blast_optional:
                blast_ok = subprocess.call(plain) == 0
            else:
                run(plain, cwd=blast_dir)
        elif is_windows:
            run([blast_script], cwd=blast_dir)
        else:
            # Use our own compiler instead of NVIDIA's build container (patch 0005).
            blast_cmd = ["bash", blast_script, "--no-docker"]
            # Parallel codegen sometimes leaves a half written header, a rerun fixes it.
            if subprocess.call(blast_cmd, cwd=blast_dir) != 0:
                print("Blast build failed, retrying once")
                if args.blast_optional:
                    blast_ok = subprocess.call(blast_cmd, cwd=blast_dir) == 0
                else:
                    run(blast_cmd, cwd=blast_dir)

        if blast_ok and not os.path.isdir(os.path.join(blast_sdk, "include")):
            if not args.blast_optional:
                sys.exit("Blast build finished but no SDK at " + blast_sdk)
            blast_ok = False

        if blast_ok:
            scons_args.append("blast_sdk=" + blast_sdk.replace("\\", "/"))
            print()
            print("Blast SDK ready:")
            print("    " + blast_sdk)
            print("SCsub copies Blast's libraries next to the Godot binary.")
        else:
            print()
            print("::warning::Blast did not build; carrying on without it (--blast-optional).")

    if args.flow:
        # Flow lives in the same checkout too (its flow/ subdirectory), with its
        # own premake5-based build. Its scripts must run from the flow/
        # directory. MSVC 14.44 turns warning C4756 (overflow in constant
        # arithmetic, in Flow's float-limit constants) into an error under
        # Flow's warnings-as-errors; CL=/wd4756 silences just that one.
        flow_dir = os.path.join(src, "flow")
        if not os.path.isdir(flow_dir):
            sys.exit("--flow needs a flow/ directory in the checkout at " + src)
        if is_windows:
            flow_script = os.path.join(flow_dir, "build.bat")
        else:
            # ARM Linux has its own script.
            flow_script = os.path.join(flow_dir, "build_aarch64.sh" if platform.machine() == "aarch64" else "build.sh")
        if not os.path.isfile(flow_script):
            sys.exit("no Flow build script at " + flow_script)
        flow_env = os.environ.copy()
        if is_windows:
            flow_env["CL"] = (flow_env.get("CL", "") + " /wd4756").strip()
        print("+ %s  (in %s)" % (flow_script, flow_dir))
        subprocess.check_call([flow_script] if is_windows else ["bash", flow_script], cwd=flow_dir, env=flow_env)

        flow_platform = "windows-x86_64" if is_windows else "linux-" + platform.machine()
        flow_bin = os.path.join(flow_dir, "_build", flow_platform, "release")
        flow_libs = ("nvflow.dll", "nvflowext.dll") if is_windows else ("libnvflow.so", "libnvflowext.so")
        missing = [name for name in flow_libs if not os.path.isfile(os.path.join(flow_bin, name))]
        if missing:
            sys.exit("Flow build finished but %s missing from %s" % (", ".join(missing), flow_bin))
        scons_args.append("flow_sdk=" + flow_dir.replace("\\", "/"))

        print()
        print("Flow ready:")
        print("    " + flow_dir)
        print("SCsub copies %s and %s next to the Godot binary automatically." % flow_libs)

    print()
    print("Build the module with:")
    print("    scons platform=%s target=editor %s" % (args.platform, " ".join(scons_args)))


def _android_ndk():
    ndk = os.environ.get("ANDROID_NDK_ROOT", "")
    if ndk and os.path.isdir(ndk):
        return ndk
    sdk = os.environ.get("ANDROID_HOME", os.environ.get("ANDROID_SDK_ROOT", ""))
    # The NDK version Godot's own Android build asks for (platform/android/detect.py).
    repo_root = os.path.abspath(os.path.join(HERE, "..", "..", ".."))
    sys.path.insert(0, os.path.join(repo_root, "platform", "android"))
    try:
        import detect  # noqa: E402

        version = detect.get_ndk_version()
    finally:
        sys.path.pop(0)
    ndk = os.path.join(sdk, "ndk", version)
    if not sdk or not os.path.isdir(ndk):
        sys.exit("--platform android needs ANDROID_NDK_ROOT, or ANDROID_HOME with ndk/%s installed" % version)
    return ndk


def build_mobile(args, src, physx, preset):
    """Cross-build the CPU-only static PhysX SDK (and Blast) for Android / iOS arm64.

    PhysX 5's generator only knows Windows and Linux presets. Android's bionic
    is close enough to Linux, and iOS reuses PhysX's Apple (macOS) code paths,
    so both build from the SDK's Linux CMake files with a cross toolchain.
    PhysX names the output folder after the CPU: bin/linux.aarch64/<config>.
    """
    build_dir = os.path.join(physx, "compiler", preset + "-" + args.config)
    sdk = os.path.join(physx, "install", preset, "PhysX")
    if os.path.isdir(build_dir):
        shutil.rmtree(build_dir)
    os.makedirs(build_dir)

    cmake = [
        "cmake",
        os.path.join(physx, "compiler", "public"),
        "-G",
        "Ninja" if shutil.which("ninja") else "Unix Makefiles",
        "--no-warn-unused-cli",
        "-DTARGET_BUILD_PLATFORM=linux",
        "-DPX_OUTPUT_ARCH=arm",
        "-DPHYSX_ROOT_DIR=" + physx,
        "-DPX_OUTPUT_LIB_DIR=" + physx,
        "-DPX_OUTPUT_BIN_DIR=" + physx,
        "-DCMAKE_BUILD_TYPE=" + args.config,
        "-DCMAKE_INSTALL_PREFIX=" + sdk,
        # Same switches as the desktop Godot presets (physx_presets/*-godot.xml).
        "-DPX_BUILDSNIPPETS=False",
        "-DPX_BUILDPVDRUNTIME=False",
        "-DPX_GENERATE_STATIC_LIBRARIES=True",
        "-DPX_CMAKE_SUPPRESS_REGENERATION=True",
        "-DPX_GENERATE_GPU_PROJECTS=False",
        "-DPX_FLOAT_POINT_PRECISE_MATH=False",
    ]
    blast_env = os.environ.copy()
    if args.platform == "android":
        ndk = _android_ndk()
        # API 24 = Godot's minimum Android SDK (platform/android/detect.py). The STL matches the engine's
        # (platform/android/SCsub ships libc++_shared.so); static PhysX archives only take its headers.
        cmake += [
            "-DCMAKE_TOOLCHAIN_FILE=" + os.path.join(ndk, "build", "cmake", "android.toolchain.cmake"),
            "-DANDROID_ABI=arm64-v8a",
            "-DANDROID_PLATFORM=android-24",
            "-DANDROID_STL=c++_shared",
        ]
        tc = os.path.join(ndk, "toolchains", "llvm", "prebuilt", "linux-x86_64" if os.name != "nt" else "windows-x86_64", "bin")
        if sys.platform == "darwin":
            tc = os.path.join(ndk, "toolchains", "llvm", "prebuilt", "darwin-x86_64", "bin")
        blast_cxx = os.path.join(tc, "aarch64-linux-android24-clang++")
        blast_ar = os.path.join(tc, "llvm-ar")
        blast_flags = ""
    else:
        if sys.platform != "darwin":
            sys.exit("--platform ios needs a Mac with Xcode (the iOS SDK only ships with Xcode)")
        # Godot's iOS minimum (platform/ios/detect.py -miphoneos-version-min).
        cmake += [
            "-DCMAKE_SYSTEM_NAME=iOS",
            "-DCMAKE_OSX_SYSROOT=iphoneos",
            "-DCMAKE_OSX_ARCHITECTURES=arm64",
            # CMake leaves the processor empty when cross-compiling to iOS; the SDK's Linux
            # scripts pick the arm64 paths (bin/linux.aarch64, NEON flags) from it.
            "-DCMAKE_SYSTEM_PROCESSOR=aarch64",
            "-DCMAKE_OSX_DEPLOYMENT_TARGET=14.0",
            "-DCMAKE_C_COMPILER=clang",
            "-DCMAKE_CXX_COMPILER=clang++",
        ]
        sysroot = subprocess.check_output(["xcrun", "--sdk", "iphoneos", "--show-sdk-path"], text=True).strip()
        blast_cxx = subprocess.check_output(["xcrun", "--sdk", "iphoneos", "--find", "clang++"], text=True).strip()
        blast_ar = subprocess.check_output(["xcrun", "--sdk", "iphoneos", "--find", "ar"], text=True).strip()
        blast_flags = "-arch arm64 -isysroot %s -miphoneos-version-min=14.0" % sysroot

    run(cmake, cwd=build_dir)
    build = ["cmake", "--build", build_dir, "--target", "install", "--parallel", str(args.jobs)]
    if args.platform == "ios" and shutil.which("ninja"):
        build += ["--", "-k", "0"]  # report every compile error in one (slow, hosted Mac) run
    run(build, cwd=build_dir)
    lib_dir = os.path.join(sdk, "bin", "linux.aarch64", args.config)
    if not os.path.isfile(os.path.join(lib_dir, "libPhysX_static_64.a")):
        sys.exit("build finished but no static libraries in " + lib_dir)

    scons_args = ["physx_sdk=" + sdk.replace("\\", "/")]
    print()
    print("PhysX SDK (%s arm64, CPU only) ready:" % args.platform)
    print("    " + sdk)

    if args.blast:
        blast_dir = os.path.join(src, "blast")
        blast_sdk = os.path.join(blast_dir, "_build", args.platform + "-arm64", "release", "blast-sdk")
        plain = [
            sys.executable,
            os.path.join(HERE, "build_blast_plain.py"),
            blast_dir,
            blast_sdk,
            "--jobs",
            str(args.jobs),
            "--cxx",
            blast_cxx,
            "--static",
            "--ar",
            blast_ar,
        ]
        if blast_flags:
            plain += ["--cxxflags=" + blast_flags]
        ok = subprocess.call(plain, env=blast_env) == 0
        if not ok and not args.blast_optional:
            sys.exit("Blast failed to build for " + args.platform)
        if ok:
            scons_args.append("blast_sdk=" + blast_sdk.replace("\\", "/"))
            print("Blast SDK (static) ready:")
            print("    " + blast_sdk)

    if args.flow:
        # Flow's shader tools run on Windows/Linux only. Their SPIR-V is the same for every
        # target, so a host build's generated headers feed the phone build of Flow's C++.
        flow_dir = os.path.join(src, "flow")
        gen = args.flow_generated
        if not gen:
            if sys.platform != "linux":
                sys.exit("--flow for %s on this host needs --flow-generated (headers from a Linux Flow build)" % args.platform)
            flow_script = os.path.join(flow_dir, "build_aarch64.sh" if platform.machine() == "aarch64" else "build.sh")
            # The editor target can fail on headless hosts; the libraries and headers come first.
            subprocess.call(["bash", flow_script], cwd=flow_dir)
            gen = os.path.join(flow_dir, "_generated", "linux-" + platform.machine(), "release")
        if not os.path.isdir(os.path.join(gen, "nvflow", "shaders")):
            sys.exit("no generated Flow shader headers at " + gen)
        flow_out = os.path.join(flow_dir, "_build", args.platform + "-arm64", "release")
        plain = [
            sys.executable,
            os.path.join(HERE, "build_flow_plain.py"),
            flow_dir,
            flow_out,
            "--generated",
            os.path.abspath(gen),
            "--cxx",
            blast_cxx,
            "--ar",
            blast_ar,
            "--jobs",
            str(args.jobs),
        ]
        if blast_flags:
            plain += ["--cxxflags=" + blast_flags]
        run(plain, cwd=flow_dir)
        scons_args.append("flow_sdk=" + flow_dir.replace("\\", "/"))
        print("Flow (static, %s arm64) ready:" % args.platform)
        print("    " + flow_out)

    print()
    print("Build the module with:")
    print("    scons platform=%s arch=arm64 target=template_release %s" % (args.platform, " ".join(scons_args)))


if __name__ == "__main__":
    main()
