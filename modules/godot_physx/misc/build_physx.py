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

--platform android / ios cross-builds the CPU-only static SDK for phones (see
docs/ideas/physx-mobile.md): Android for arm64 and x86_64 (emulators,
Chromebooks), iOS for arm64 devices. --platform ios-simulator is the iOS SDK for
Xcode's simulator, arm64 and x86_64. NVIDIA ships no Android or iOS presets for
PhysX 5, so this drives the SDK's Linux CMake files directly with the Android
NDK toolchain (ANDROID_NDK_ROOT, or ANDROID_HOME/ndk/<version Godot asks for>)
or Xcode's iOS SDK (on a Mac). --blast then builds Blast's four libraries as
static archives with build_blast_plain.py, and --flow builds Flow as one static
archive with build_flow_plain.py (shader headers from a Linux Flow build, see
--flow-generated). --gpu is Windows and Linux only.

--platform macos builds the same static CPU SDK, Blast and Flow on a Mac for
both CPUs of Godot's universal build (arm64 and x86_64): PhysX into
bin/linux.<aarch64|x86_64>, Blast and Flow as universal archives.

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
        help="with --platform android|ios|ios-simulator|macos --flow: Flow's generated shader headers (flow/_generated/<host>/release) "
        "from a Windows or Linux build; default: build them here with flow/build.sh (Linux hosts only)",
    )
    ap.add_argument(
        "--platform",
        choices=["windows", "linuxbsd", "macos", "android", "ios", "ios-simulator"],
        default="windows" if os.name == "nt" else "linuxbsd",
        help="target platform / scons platform= value (default: autodetected from the host)",
    )
    ap.add_argument(
        "--src",
        metavar="DIR",
        help="PhysX checkout to build in (default: a 'physx-sdk' directory beside the Godot repo). Without a .git in it "
        "the sources are downloaded, over any that are there",
    )
    ap.add_argument("--ref", default=PHYSX_REF, help="git ref to check out when cloning (default: %(default)s)")
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 4, help="parallel build jobs")
    ap.add_argument("--config", default="release", choices=["release", "checked", "profile", "debug"])
    args = ap.parse_args()

    # Static CPU-only builds through the SDK's Linux CMake files (no NVIDIA preset for these).
    mobile = args.platform in ("android", "ios", "ios-simulator", "macos")
    if mobile and args.gpu:
        sys.exit("--gpu needs CUDA (Windows and Linux); Android, iOS and macOS are CPU only")

    if mobile:
        preset_base = args.platform + "-godot"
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

    # A download that broke off leaves .git without a commit: start over.
    if (
        not os.path.exists(os.path.join(src, ".git"))
        or subprocess.call(["git", "rev-parse", "-q", "--verify", "HEAD"], cwd=src, stdout=subprocess.DEVNULL) != 0
    ):
        # Not "git clone": the folder can already hold another platform's finished libraries (CI restores them from its
        # cache), and clone refuses a folder that isn't empty. Those stay; source files are put back as they were.
        os.makedirs(src, exist_ok=True)
        run(["git", "init", "-q"], cwd=src)
        run(["git", "fetch", "--depth", "1", PHYSX_REPO, args.ref], cwd=src)
        run(["git", "checkout", "-q", "-f", "--detach", "FETCH_HEAD"], cwd=src)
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
            # Flow's build recompiles a shader when its .hlsl is newer than its generated header, but not when a file it
            # includes is: a checkout built before the patch would keep the old shaders.
            if "/shaders/" in open(patch, encoding="utf-8").read():
                shutil.rmtree(os.path.join(src, "flow", "_generated"), ignore_errors=True)

    if mobile:
        build_static(args, src, physx, preset)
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


def _xcrun(sdk, *what):
    return subprocess.check_output(["xcrun", "--sdk", sdk] + list(what), text=True).strip()


def _static_slices(args):
    """One entry per CPU slice to build: (arch, PhysX CPU folder name, extra CMake args, C++ compiler, ar, C++ flags)."""
    if args.platform == "android":
        ndk = _android_ndk()
        tc_host = "windows-x86_64" if os.name == "nt" else ("darwin-x86_64" if sys.platform == "darwin" else "linux-x86_64")
        tc = os.path.join(ndk, "toolchains", "llvm", "prebuilt", tc_host, "bin")
        # API 24 = Godot's minimum Android SDK (platform/android/detect.py). The STL matches the engine's
        # (platform/android/SCsub ships libc++_shared.so); static PhysX archives only take its headers.
        slices = []
        for arch, cpu, abi in (("arm64", "aarch64", "arm64-v8a"), ("x86_64", "x86_64", "x86_64")):
            cmake = [
                "-DCMAKE_TOOLCHAIN_FILE=" + os.path.join(ndk, "build", "cmake", "android.toolchain.cmake"),
                "-DANDROID_ABI=" + abi,
                "-DANDROID_PLATFORM=android-24",
                "-DANDROID_STL=c++_shared",
            ]
            cxx = os.path.join(tc, cpu + "-linux-android24-clang++")
            slices.append((arch, cpu, cmake, cxx, os.path.join(tc, "llvm-ar"), ""))
        return slices
    if sys.platform != "darwin":
        sys.exit("--platform %s needs a Mac with Xcode" % args.platform)
    if args.platform == "ios":
        sysroot = _xcrun("iphoneos", "--show-sdk-path")
        # Godot's iOS minimum (platform/ios/detect.py -miphoneos-version-min).
        cmake = [
            "-DCMAKE_SYSTEM_NAME=iOS",
            "-DCMAKE_OSX_SYSROOT=iphoneos",
            "-DCMAKE_OSX_ARCHITECTURES=arm64",
            "-DCMAKE_OSX_DEPLOYMENT_TARGET=14.0",
        ]
        flags = "-arch arm64 -isysroot %s -miphoneos-version-min=14.0" % sysroot
        return [("arm64", "aarch64", cmake, _xcrun("iphoneos", "--find", "clang++"), _xcrun("iphoneos", "--find", "ar"), flags)]
    if args.platform == "ios-simulator":
        sysroot = _xcrun("iphonesimulator", "--show-sdk-path")
        cxx = _xcrun("iphonesimulator", "--find", "clang++")
        ar = _xcrun("iphonesimulator", "--find", "ar")
        slices = []
        for arch, cpu in (("arm64", "aarch64"), ("x86_64", "x86_64")):
            cmake = [
                "-DCMAKE_SYSTEM_NAME=iOS",
                "-DCMAKE_OSX_SYSROOT=iphonesimulator",
                "-DCMAKE_OSX_ARCHITECTURES=" + arch,
                "-DCMAKE_OSX_DEPLOYMENT_TARGET=14.0",
            ]
            slices.append((arch, cpu, cmake, cxx, ar, "-arch %s -isysroot %s -mios-simulator-version-min=14.0" % (arch, sysroot)))
        return slices
    # macOS: both slices of Godot's universal build, with the minimums platform/macos/detect.py uses.
    sysroot = _xcrun("macosx", "--show-sdk-path")
    cxx = _xcrun("macosx", "--find", "clang++")
    ar = _xcrun("macosx", "--find", "ar")
    slices = []
    for arch, cpu, minimum in (("arm64", "aarch64", "11.0"), ("x86_64", "x86_64", "10.13")):
        cmake = [
            # Named explicitly so CMake takes CMAKE_SYSTEM_PROCESSOR below for both slices, not the host's.
            "-DCMAKE_SYSTEM_NAME=Darwin",
            "-DCMAKE_OSX_SYSROOT=macosx",
            "-DCMAKE_OSX_ARCHITECTURES=" + arch,
            "-DCMAKE_OSX_DEPLOYMENT_TARGET=" + minimum,
        ]
        slices.append((arch, cpu, cmake, cxx, ar, "-arch %s -isysroot %s -mmacosx-version-min=%s" % (arch, sysroot, minimum)))
    return slices


def _lipo(inputs, output):
    os.makedirs(os.path.dirname(output), exist_ok=True)
    run(["lipo", "-create"] + inputs + ["-output", output], cwd=os.path.dirname(output))


def build_static(args, src, physx, preset):
    """Build the CPU-only static PhysX SDK (and Blast, Flow) for Android, iOS or macOS.

    PhysX 5's generator only knows Windows and Linux presets. Android's bionic
    is close enough to Linux, and iOS and macOS take PhysX's Apple code paths,
    so all three build from the SDK's Linux CMake files with the target's
    toolchain. PhysX names the output folder after the CPU:
    bin/linux.<aarch64|x86_64>/<config>. Android, macOS and the iOS simulator
    build both CPUs into one install. Blast and Flow come out as universal
    (lipo) archives on Apple, and in a folder per CPU on Android
    (_build/android-<arch>), whose archives hold one CPU each.
    """
    sdk = os.path.join(physx, "install", preset, "PhysX")
    slices = _static_slices(args)
    for arch, cpu, extra, _, _, _ in slices:
        build_dir = os.path.join(physx, "compiler", "%s-%s-%s" % (preset, arch, args.config))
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
            "-DPX_OUTPUT_ARCH=" + ("arm" if cpu == "aarch64" else "x86"),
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
        ] + extra
        if args.platform != "android":
            # CMake leaves the processor empty (iOS) or sets the host's (macOS) when cross-compiling;
            # the SDK's Linux scripts pick the output folder and CPU flags from it.
            cmake += ["-DCMAKE_SYSTEM_PROCESSOR=" + cpu, "-DCMAKE_C_COMPILER=clang", "-DCMAKE_CXX_COMPILER=clang++"]
        run(cmake, cwd=build_dir)
        build = ["cmake", "--build", build_dir, "--target", "install", "--parallel", str(args.jobs)]
        if args.platform != "android" and shutil.which("ninja"):
            build += ["--", "-k", "0"]  # report every compile error in one (slow, hosted Mac) run
        run(build, cwd=build_dir)
        lib_dir = os.path.join(sdk, "bin", "linux." + cpu, args.config)
        if not os.path.isfile(os.path.join(lib_dir, "libPhysX_static_64.a")):
            sys.exit("build finished but no static libraries in " + lib_dir)

    archs = "+".join(sl[0] for sl in slices)
    scons_args = ["physx_sdk=" + sdk.replace("\\", "/")]
    print()
    print("PhysX SDK (%s %s, CPU only) ready:" % (args.platform, archs))
    print("    " + sdk)

    # The platform the archives are for: iOS devices and simulators can't be told apart by CPU (config.py reads it).
    with open(os.path.join(sdk, "godot_platform.txt"), "w") as f:
        f.write(args.platform + "\n")

    # Where the module looks: _build/<platform>-<arch>, or _build/<platform> for universal archives.
    universal = args.platform in ("macos", "ios-simulator")
    out_name = args.platform if universal else args.platform + "-" + slices[0][0]

    if args.blast:
        blast_dir = os.path.join(src, "blast")
        blast_sdk = os.path.join(blast_dir, "_build", out_name, "release", "blast-sdk")
        ok = True
        slice_sdks = []
        for arch, _, _, cxx, ar, flags in slices:
            out = os.path.join(blast_dir, "_build", "%s-%s" % (args.platform, arch), "release", "blast-sdk")
            plain = [sys.executable, os.path.join(HERE, "build_blast_plain.py"), blast_dir, out, "--jobs", str(args.jobs)]
            plain += ["--cxx", cxx, "--static", "--ar", ar]
            if flags:
                plain += ["--cxxflags=" + flags]
            if subprocess.call(plain) != 0:
                ok = False
                break
            slice_sdks.append(out)
        if ok and universal:
            if os.path.isdir(blast_sdk):
                shutil.rmtree(blast_sdk)
            shutil.copytree(os.path.join(slice_sdks[0], "include"), os.path.join(blast_sdk, "include"))
            for lib in sorted(f for f in os.listdir(os.path.join(slice_sdks[0], "bin")) if f.endswith(".a")):
                _lipo([os.path.join(d, "bin", lib) for d in slice_sdks], os.path.join(blast_sdk, "bin", lib))
        if not ok and not args.blast_optional:
            sys.exit("Blast failed to build for " + args.platform)
        if ok:
            scons_args.append("blast_sdk=" + blast_sdk.replace("\\", "/"))
            print("Blast SDK (static) ready:")
            print("    " + blast_sdk)

    if args.flow:
        # Flow's shader tools run on Windows/Linux only. Their SPIR-V is the same for every
        # target, so a host build's generated headers feed this build of Flow's C++.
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
        flow_out = os.path.join(flow_dir, "_build", out_name, "release")
        slice_libs = []
        for arch, _, _, cxx, ar, flags in slices:
            out = os.path.join(flow_dir, "_build", "%s-%s" % (args.platform, arch), "release")
            plain = [sys.executable, os.path.join(HERE, "build_flow_plain.py"), flow_dir, out, "--generated", os.path.abspath(gen)]
            plain += ["--cxx", cxx, "--ar", ar, "--jobs", str(args.jobs)]
            if flags:
                plain += ["--cxxflags=" + flags]
            run(plain, cwd=flow_dir)
            slice_libs.append(os.path.join(out, "libnvflow_static.a"))
        if universal:
            _lipo(slice_libs, os.path.join(flow_out, "libnvflow_static.a"))
        scons_args.append("flow_sdk=" + flow_dir.replace("\\", "/"))
        print("Flow (static, %s %s) ready:" % (args.platform, archs))
        print("    " + flow_out)

    print()
    print("Build the module with:")
    arch_arg = "arch=arm64" if len(slices) == 1 else "arch=<arm64|x86_64>"
    scons_platform = "ios ios_simulator=yes" if args.platform == "ios-simulator" else args.platform
    print("    scons platform=%s %s target=template_release %s" % (scons_platform, arch_arg, " ".join(scons_args)))


if __name__ == "__main__":
    main()
