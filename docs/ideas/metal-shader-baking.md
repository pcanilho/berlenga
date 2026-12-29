# Baking shaders for iPhones and Macs on any computer

The shader baker compiles a project's shaders at export, so a player's device doesn't at its first launch
([mobile-loading.md](mobile-loading.md)). For Apple's platforms it worked only in a macOS editor. This note is about doing
it from Linux and Windows (issue 1200).

## What a baked Metal shader is

GLSL becomes SPIR-V, SPIRV-Cross turns that into Metal's language (MSL), and Apple's compiler turns MSL into a `.metallib`.
Only the last step needs Apple's compiler. A baked shader holds the MSL and, when Xcode's Metal toolchain was there, the
`.metallib` too. The driver loads either: without a library, the device compiles the MSL, which is also what a macOS
export without the toolchain gives it.

So a Linux or Windows editor can take away the engine's own compiles (GLSL to MSL, what `shader_variants_compiled`
counts), not Metal's. How long Metal's takes on a phone has not been measured here.

## What others do (looked up December 2026)

- **Godot** has the baker since [PR 102552](https://github.com/godotengine/godot/pull/102552), for Metal in macOS editors
  only. [Issue 122014](https://github.com/godotengine/godot/issues/122014) (open): baked shaders carry the editor's driver name
  as a define, not the target's.
- **Unreal** compiles for iOS on Windows with Apple's Metal Developer Tools for Windows, which each user downloads with an
  Apple developer account
  ([docs](https://dev.epicgames.com/documentation/en-us/unreal-engine/using-the-windows-metal-shader-compiler-for-ios-in-unreal-engine)).
- **Apple** lists those [tools](https://developer.apple.com/metal/tools/) for Windows and names no Linux version. The
  [Metal shader converter](https://developer.apple.com/metal/shader-converter) has a Windows version too, but starts from
  DXIL.
- **xtool** ([issue 15](https://github.com/ios-linux/xtool/issues/15)) runs Apple's Windows compiler under Wine on Linux; its
  author says that the tools can't be redistributed.
- **banane** ([PR 71](https://github.com/pommelabs/banane/pull/71)) writes libraries without Apple's tools, through
  clang. By its own list it has no argument buffers, no function constants and no textures but `texture2d`: the engine's shaders
  use all of those.

**Licence.** The [Xcode and Apple SDKs Agreement](https://images.apple.com/legal/sla/docs/xcode.pdf) forbids redistribution
and use on other makes of computers. It doesn't mention the Windows tools, whose own terms come with the installer and were
not read. Nothing of Apple's is shipped or called by a Linux or Windows editor.

## Decision

Bake MSL on Linux, Windows and Intel Macs, with no tool to install. A `.metallib` still needs a Mac with Xcode's Metal
toolchain. Apple's Windows compiler can be added for users who install it, once its terms have been read.

## Design

- Editors without the Metal driver build three parts of it (`metal_baker` in `SConstruct`): the device profiles, the shader
  container and SPIRV-Cross. `METAL_ENABLED` stays off, since the renderers read it as "the driver is here".
  `metal_enums.h` has the few Metal constants a container stores, and the engine's own SHA-256 replaces Apple's.
- **The same cache key as the phone's.** A baked shader is found by a hash of its source and defines, so whatever the
  editor's GPU decides has to be decided as the phone does:
  - the driver's name (`RENDER_DRIVER_...`) and the SPIR-V version are the target's;
  - volumetric fog is baked with atomics on images, which a PC's driver may not have asked for;
  - scene shaders are baked in half precision only, since the Metal driver always has it. Vulkan and Direct3D exports
    keep both precisions, as some of their GPUs lack it.
- **What a game turns on while it runs.** Mobile makes ambient occlusion, contact shadows, skin and GSR 2 at their first
  use, so an exporting editor had none of their shaders. The baker now makes them, with the scene shaders' depth and motion
  variants, as it always did on Forward+. No scene tells beforehand: a quality step or a script can turn them on. SDFGI
  stays out, for its size. Mobile no longer makes the shaders of SSIL and reflections, which it never draws.
- **Which Metal version.** A `.metallib` must fit the oldest system that the preset allows. Source has no such limit, and
  iOS 14's Metal would lose argument buffers and atomics on images. So source is baked for iOS 17, macOS 14 and visionOS 2.4,
  or the preset's minimum if that is newer.
- **A device that can't use a baked shader compiles it.** The driver said "will be recompiled", but `ShaderRD` gave up on
  the whole group, and what it draws was missing. It affected exports from a Mac as well: an older GPU or system than the
  shader was baked for. Now that variant is compiled from its source and saved in the device's own cache.

## Checked (28 Dec, Linux editor, software Vulkan)

No phone was used yet. Each project was exported for iOS with `--export-pack`, then run on Linux by a test build that asks
for shaders as an iPhone does: same driver name, half precision, atomics on images, the `mobile` settings.

| | Shader stages baked | Unusable | Groups the run asked for | Found |
| --- | --- | --- | --- | --- |
| Mobile, `docs/bench/mobile_loading` with its recorded list | 835 | 0 | 70 | 70 |
| Forward+, a scene with volumetric fog and a fog volume | 421 | 0 | 87 | 87 |

- That run can't use Metal shaders, so it compiled each one from source and drew the scene: the new fallback at work.
- The Linux export of the same project still compiles 0 variants at launch.
- Not measured: the time saved on an iPhone, and `shader_variants_compiled` there.
- **Apple's compiler** (GitHub Mac, Metal 3.1, iOS 17) compiled 2,421 of 2,425 baked stages of these projects, of variants
  of them and of a crowd scene. The other 4 were the sky's compute passes, whose derivatives Metal doesn't have in compute shaders.
  No Apple device asks for them; the baker leaves them out now.

### Precision and effects

A scene of 5 scene shaders with ambient occlusion, contact shadows, skin and GSR 2, no recorded list:

| | Before | After |
| --- | --- | --- |
| Groups an iPhone would ask for and not find | 31 | 0 |
| iOS pack | 3.82 MB | 3.16 MB |
| Linux pack | 2.77 MB | 3.42 MB |
| Variants the Linux export compiles | 99 | 6 |

- Both runs also miss a preview shader that only editor builds make, not counted here for the iPhone; the 6 left on Linux are that one.
- 17.2 of the 35.6 MB of a larger project's iOS pack were full precision scene shaders.
- The picture is the same to the bit.

## What depends on the editor's computer must not be in a key

The baker runs on another computer than the player's. Three times a shader's key held that computer's answer, and phones
missed the baked file without an error (they compile it themselves, so only the first launch is slower):

- `NO_SUBGROUP_ARITHMETIC`: `ShaderRD::device_define()` keeps such a line out of what is baked.
- The weather sky's table was compiled in only on GPUs without compute derivatives. Now the project setting alone decides.
- `--record-shaders` on a computer used the computer's project settings: `--record-shaders-for ios` uses the phone's.

## The same text as a Mac editor's (29 Dec)

Linux and Mac editors of one commit (841fbf9286) exported `docs/bench/mobile_loading` with its recorded list for iOS, the Macs
(GitHub's, Intel) with Xcode's Metal compiler hidden. v0.1.2's universal editor did the same on Apple silicon. Before the fixes
below 218 of 957 stages had the same text, now all 924 that both packs hold (a smaller test build, without the PhysX fluids), and their containers byte for byte. Found:

- **`__restrict`.** glslang is patched to leave the `restrict` decoration of buffers out where it is built for Apple's
  platforms ([godot#115893](https://github.com/godotengine/godot/issues/115893): M1-class GPUs hang with MSAA). A Linux or
  Windows build of it still writes the decoration, so the shader container now removes it before the MSL is written.
- **Variants this editor's GPU can't run.** An Intel Mac has no buffer device addresses, so its bakes lacked the batched instance
  state and the culling of mesh parts, which iPhones ask for. `ShaderRD::set_variant_baked_if_disabled()` names such variants.
  A software GPU likewise turned off Forward+'s ubershader variants, and one missing variant costs its whole group.
- **Shaders over the GPU's limit of varyings** (31 on Apple's) fail in a Mac editor and on the phone alike; a Linux editor bakes
  them unseen. `BERLENGA_MAX_SHADER_VARYINGS=31` shows them on any computer.

Forward+, on Vulkan, had the same kind of gap: groups that a view turns on at run time (prepass motion vectors, triangle IDs)
were not baked. `enable_features()` turns on those that the project's settings can ask for. Not baked yet: `blend_oit`, the
path tracer's capture and mesh shading. A test scene with ambient occlusion and GSR 2, exported and run on software Vulkan
with the ubershaders a GPU uses, compiled 176 variants at its first launch before, 6 after, those of an editor-only preview.
