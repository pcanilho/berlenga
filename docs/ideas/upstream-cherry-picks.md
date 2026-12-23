# Vanilla Godot fixes worth picking before the next NVIDIA sync

Status: tiers 1 to 5 picked on 2026-11-30 (see "What went in" at the end).
Date: 2026-11-30.

## Where the bases stand

- Our `main` follows NVIDIA-RTX/godot `nvidia-pt-dlss` (2 Nov), whose vanilla base is master of
  23 Jun 2026 (`c3e6b2c09`, #119319).
- Vanilla master is now `7c97c2977` (26 Nov, "Bump version to 4.8-rc"): 3,388 commits, 1,672 merged PRs ahead.
- NVIDIA's `nvidia-pt-dlss-dev` already merged vanilla master of 30 Oct (`95c0fa5fe`) on 2 Nov
  (`c412388c8`, then "Fix build after upstream merge"). So 1,427 of the 1,672 PRs are already sitting on
  NVIDIA's dev branch, with their renderer conflicts resolved by NVIDIA. Only 245 PRs (31 Oct to 26 Nov)
  are not there yet.

Consequence: a full vanilla merge stays off the table, as agreed. Picks are worth it only where they fix
something we hit now; anything picked now that is also on NVIDIA's dev branch comes back as the same patch at
sync time and merges as a no-op, so clean picks cost little later. Picks that conflict here usually depend on
earlier vanilla refactors and are better left to the sync.

## Method

All 1,672 vanilla merges in `c3e6b2c09..godotengine/master` were listed with their files. Docs, translations,
.NET, mobile/web/macOS platforms, CI and tests were dropped, then titles screened for crashes, freezes, speed,
threading, physics, import, GDScript and precision. About 60 candidates were test-cherry-picked
(`git cherry-pick -m 1 --no-commit`) onto `main` at `37888c8a`. "Clean" below means it applied with no conflict.
"NV" means it is already on NVIDIA's dev branch; "new" means after 30 Oct.

## Ranked picks

### 1. Editor on huge worlds (freezes, precision, data safety)

| PR | What | Apply | Base |
|---|---|---|---|
| #121477 | Editor freelook and panning precision far from the origin (doubles for camera position, also in single-precision builds) | clean | NV |
| #122618 | Lazy editor settings saving (no disk write on every settings change) | clean | NV |
| #122395 | Redundant resource scans on scene tree updates | clean | NV |
| #124112 | Recursive re-run of filesystem scan actions | clean | NV |
| #120942 | Removing many child nodes is much faster (generated content rebuilds) | clean | NV |
| #111165 | `Node::is_ancestor_of` fast path for nodes in the tree | clean | NV |
| #124048 | "Ignore external changes" overwrote other open scenes with the current one (data loss) | clean | NV |
| #123728 | Selecting files in the FileSystem dock | clean | NV |
| #122829 | `EditorFileSystem` leaks a `ScannedDirectory` per scan | clean | NV |
| #121505 | Editor progress dialogs also show on the OS taskbar (fits the "every freeze shows progress" rule) | clean | NV |

### 2. Crashes and threading in core

| PR | What | Apply | Base |
|---|---|---|---|
| #125012 | Broken double-checked locks in `Object` | clean | new |
| #121504 | Missing lock guards in `BVH` | clean | NV |
| #120825 | `CowData` briefly null during pointer assignment (race) | clean | NV |
| #121161 | Only one main thread, no needless release | clean (7 files) | NV |
| #123546 + #124892 | ClassDB default property value race, then a deadlock in the same code | conflict with our `c8d72b46d` | NV / new |
| #124990 | Race when several threads flush `CommandQueueMT` | conflict with our `3cbf8b933` | new |

For the ClassDB pair, take upstream's version and drop ours: same bug, and upstream's later deadlock fix builds
on its own version, so keeping ours means a conflict at every sync. For `CommandQueueMT`, port by hand: our
change only skips repeated wakes of the pump, upstream's moves the lock out of `_push_internal`; they compose.

### 3. GDScript and core containers

| PR | What | Apply | Base |
|---|---|---|---|
| #125327 | Double free when a constructor call fails | clean | new |
| #121740 | Crash on integer division / modulo overflow | clean | NV |
| #118813 | Fewer refcount changes in the VM | clean | NV |
| #119080 | Custom iterator speed | clean | NV |
| #118808 | Multi-threaded debug calls | clean | NV |
| #123320 | Script editor syntax highlighting speed | clean | NV |
| #121342 | `HashMap` lookup speed | clean | NV |
| #123490 | `Dictionary::assign` without a copy | clean | NV |
| #121533 | `Vector::append_array` speed | clean | NV |

### 4. Import

| PR | What | Apply | Base |
|---|---|---|---|
| #125467 | Uninstanced scenes not reloading after reimport | clean | new |
| #123301 | Crash reloading an imported scene | clean | NV |
| #125275 | glTF parse errors now fail the import instead of half-importing | clean | new |
| #122494 | Lightmap UV unwrap cache insertion bug | clean | NV |

### 5. Physics (Jolt only; PhysX is unaffected)

Worth it only where scenes still run on Jolt.

| PR | What | Apply | Base |
|---|---|---|---|
| #120895 | Crash when Jolt's temp buffer is set above 2047 MiB | clean | NV |
| #122996 | Joint motor plus spring uses the right motor state | clean | NV |
| #121260 | Jolt 5.6.0 (154 files) | clean | NV, leave to sync |

## Leave to the NVIDIA sync

- Rendering: #121891 (driver crash workaround for `STORE_OP_DONT_CARE`), #120858 (use-after-return in instance
  shader parameters), #121409 (shader struct comparison crash), #124471 (Vulkan debug name crash), #121835 and
  #123319 (shader compile CPU) all apply clean, but NVIDIA's dev branch already has them next to its own renderer
  changes. Pick #121891 alone now only if that crash shows up on the PC.
- #121641 (multimesh command buffer leak) and #125146 (AMD integrated memory limit) conflict with files both
  NVIDIA and we changed.
- Depend on earlier vanilla refactors, conflict here, come with the sync: #121879 (gizmo updates), #123024
  (UID cache during scan), #124653 (repeated resource counting), #124672 (scene duplication), #109514
  (`DynamicBVH`), #122916, GDScript hot reload and shutdown fixes (#124419, #117438, #121762, #120976), container
  type checks (#123531, #123788, #123810), #124315 and #118236 / #120267 (GodotPhysics / Jolt).

## How picks would land

One commit per PR, `git cherry-pick -m 1 -x`, subject kept, body naming the vanilla PR and its author. Clang
syntax pass on touched C++ (plain and `-DREAL_T_IS_DOUBLE`), full build, then the editor bench
(`docs/bench/editor`) before and after the tier 1 picks.

## What went in (2026-11-30)

- 28 clean picks from tiers 1 to 5, one commit each, subject prefixed `Upstream:`, body naming the vanilla PR,
  its authors and merge commit.
- ClassDB: our `c8d72b46d` reverted for #123546 + #124892 (same fix, upstream's shape).
- `CommandQueueMT`: #124990 merged by hand with our pump-wake change.
- Dropped: #122996 (Jolt motor state) needs Jolt 5.6's `EMotorState::PositionAndVelocity`; it comes with #121260
  at the sync.
- Checked: clang `-fsyntax-only` on every touched file that the editor build compiles (plain and
  `-DREAL_T_IS_DOUBLE`), full editor build, `docs/bench/editor` check in the editor and the game: all pass.

## Default-value cache reading required virtuals (2026-11-30)

- Before the move to background threads, `ClassDB::class_get_default_property_value()` skipped properties that
  already had an explicit default (`ADD_PROPERTY_DEFAULT`). Both our old fix (`c8d72b46d`) and upstream's
  #123546 + #124892 read every property from a bare instance, so the editor's doc cache rebuild made
  `MultiplayerPeerExtension` and `WebRTCDataChannelExtension` call required virtuals and log errors.
- Upstream reported it as godotengine/godot#125453 and fixed the symptom in #125495 (16 Nov, after NVIDIA's dev
  base): those classes are registered virtual, so they are never instantiated. `class_db.cpp` on vanilla master
  still reads every property.
- Fork main has both: `b6f5ce42a` (skip explicit defaults again, for any class) and #125495 picked.
- At the NVIDIA sync: `class_db.cpp` conflicts only in that hunk; keep `b6f5ce42a`'s skip on top of upstream's
  version. If upstream restores the skip itself, take theirs and drop ours.

## Shader compile speed picks (2026-12-06)

- #121835 (spirv-reflect `FindNode` lookup table) and #123319 (glslang preprocessor memcpy), both by Stuart Carnie,
  picked as `Upstream:` commits; their thirdparty patches are numbered 0004 here because our 0003s differ.
  At the NVIDIA sync take upstream's files and drop our numbering. Measurements in `pipeline-precompilation.md`.

## XR / multiview uniform sets (2026-12-15)

The fork's base predates upstream master's multiview fixes, so every stereo frame (Native mobile interface,
`use_xr`, `xr/shaders/enabled`) logged uniform set and texture type errors, and the scene, the tonemapper and the
final blit drew nothing. These are ported by hand to match upstream master's code (no upstream commit ids at hand):
`SceneShaderForwardClustered::get_default_shader_rd(bool multiview)` for the render pass set, the cluster builder
set up on layer 0 (`get_depth_texture(0)`, `get_internal_texture(0)`), the 2D array black default glow texture for
multiview tonemapping, and the blit uniform set made against the mode's own shader variant. One fork-only fix on top:
binding 40 (two-layer refraction, `color_buffer_peel`) gets a 2D default in multiview, where the shader aliases it to
`color_buffer`. At the NVIDIA sync take upstream's versions of the four ported hunks. Guard: precheck's XR smoke
(`docs/bench/xr_smoke`).
