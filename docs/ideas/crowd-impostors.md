# Animated impostors for far crowd figures

Status: 29 Dec 2026, built (issue #1217); faster frames on a Galaxy A35 when every figure is a card; GPU times on an RTX 4090 and an iPhone still to come. The last LOD of an animated `MultiMesh` (mobile-animated-crowds.md).

## Why

A far figure of an animated crowd is still a skinned mesh. At 10 to 30 pixels its lowest LOD (about 50 triangles) has
triangles of a few pixels each, every vertex reads four bones, and its bones are posed on the GPU. A card with the figure
drawn on it ahead of time has 6 triangles and no bones.

## What engines and papers do (read 28 Dec 2026, newest first)

- **Unreal Impostor Baker** (UE 5.9 documentation, changed in 5.5 and later,
  dev.epicgames.com/documentation/en-us/unreal-engine/impostor-baker-plugin-in-unreal-engine): normal, albedo and depth
  baked per view and lit at run time; full sphere, upper hemisphere or a ring of views. The sprite is **cut to the
  object's shape** (8 triangles) rather than a full quad. Desktop blends the three nearest frames; **mobile reads one**.
  Static objects only.
- **"From Far and Near: Perceptual Evaluation of Crowd Representations Across Levels of Detail"** (arXiv 2510.20558,
  2025): meshes near, Gaussians in between, impostors "the cheapest and most scalable choice" far off. One tile per pose,
  cut to the box of its alpha. Impostors, it notes, cannot blend animations.
- **CrowdSplat** (arXiv 2501.17792, 2025) and its evaluation (2501.17085): crowds as animated Gaussians. Needs sorting and
  blending, the dearest thing on a tile-based chip: not for phones.
- **Reshadable impostors with level of detail** (Wu et al., Computer Graphics Forum 44(4), 2025, doi 10.1111/cgf.70183):
  geometry and material per view, lit under moving lights.
- **Vulkanised 2025, Arm (Harris)** and Arm's notes on the Immortalis-G925's fragment pre-pass: a draw with `discard` runs
  the start of its fragment shader twice and hides less behind it. Few cut pixels matter more than few triangles.
- **Open engines, 2026**: Foreplay (PR 1097; 10,000 figures in four levels, the last octahedral impostors from an atlas, 55 m
  out; its review found that figures standing still froze in mid-stride, as only the walk was baked), and several more
  with one atlas per clip.
- **Shipped games**: no 2024 to 2026 talk that explains animated far crowds was found. Assassin's Creed Shadows (GDC 2025)
  covers its world's LOD, not its people.

Still the base: Tecchia et al., "Image-Based Crowd Rendering" (2002; a sheet per pose, cards lit from stored normals);
Dobbyn et al., "Geopostors" (I3D 2005; mesh near, impostor where a texel is a pixel, without a pop); Kavan et al.,
"Polypostors" (2008); Persson, "Triangle trimming" (2009; polygons cut to a sprite's coverage); Castano, "Computing alpha
mipmaps" (2010; coverage kept at every mip); Woo, "The shadow depth map revisited" (1992; midpoint shadow maps); Beacco
et al., "A Survey of Real-Time Crowd Rendering" (2016).

## Design

**`AnimatedImpostor`** (`scene/resources/3d/animated_impostor.h`) is baked on the CPU from a mesh and its
`BakedBoneAnimation`, by the importer or a script, headless too.

- For each clip `poses` poses, `views` views round the figure and `tilts` from the side to `max_tilt` above. A clip that
  is not chosen keeps one pose, so no figure ever shows another clip's action.
- A frame holds what lights the figure: albedo and coverage in one texture; the normal, in the frame's own axes, how far the
  surface stands before the card, and roughness in another. Each frame is drawn at 4 x 4 samples a texel.
- Frames stand in equal cells of a texture array, each figure in its cell's corner, so a cell is as large as the largest
  outline, not as every pose's together. Mips stop at the third, before cells mix, and keep the share of texels over the
  cut that the first has.
- **The card.** Eight corners in a fan: the frame's box with its four corners cut as far as the outline lets them
  (Persson's trimming with the cuts fixed at 45 degrees of the box), read from a table in the vertex shader.
- **It leans with the body.** A card at right angles to the eye, seen from above, has a standing figure's head half a
  metre in front of it and its feet half a metre behind. So the bake fits a plane through the middle of the body
  (half way from its front to its back, texel by texel) and the card stands in that plane. It meets the ground where the
  feet do, and in a shadow map it is Woo's midpoint surface: the side in the light is before it, the other behind. The baked
  depth moves the lit point off the card, so lamps and shadows meet the body's own surface.
- **One sample.** The nearest view, pose and mip, not a blend: two half-faded walks look like neither, and cost double.
- **Colours.** A figure's own colour (`set_animated_instance_color()`) goes where its material takes it: everywhere, nowhere,
  or, when only some surfaces do (a shirt, not a face), by a mask of its own.
- A material that glows, is unshaded or see-through, or a shader that isn't a standard material's, is refused with the reason, and the
  figures stay meshes, unless the project draws the cards itself (next).

**A project's own shader on the cards** (issue #1244). Near figures often take light in their material: baked lamps read by world
position, a flash per figure. `AnimatedImpostor.material` is a `ShaderMaterial` that draws the cards, and `berlenga/crowd_card.gdshaderinc`,
a shader include built into the engine, does the card's part. The built-in card shader is the same include and nothing more. This is how the shipped
tools split it: Unreal's Impostor Baker has a parent material with functions a project wires its own inputs into; Amplify Impostors
is a node in its shader editor. Reading the figure's surface position, not the card's, is what makes world-space light agree.

- The parameters go to the material on the server only, so a saved material holds no pictures. One material can so draw one
  impostor's cards; a second is refused with the reason.
- With a material set, the bake takes glowing, unshaded and per-figure looks. For a shader it can't read, `bake()` takes a standard
  material per surface.
- `COLOR` and `INSTANCE_CUSTOM.zw` are the figure's own on the card as on the mesh; `x` and `y` are the pose and the fade.
- `states.tscn`, `cards_material`: a material that adds nothing gives the built-in picture to the byte. `cards_lamp_map`: a lamp map by
  world position and a flash per figure, mesh against cards within 0.1 percent in brightness on the three renderers.
- The shader baker takes this shader from the impostor like the built-in one: an exported Mobile project compiles the same 10 scene shader
  variants at its first launch with either.

**Where a figure is a card.** `rendering/mesh_lod/lod_change/crowd_impostor_pixels` (16), or a crowd's own `MultiMesh.impostor_pixels`, is the height on screen at which the card takes over. Each frame
the culling turns it into a distance from the views' projection. The crowd's own per-figure visibility range (the
GPU culling pass) ends there and the cards' begins, over `impostor_fade`'s band with the same dither. Shadow maps use the
same test from the same eye. The cards are one more MultiMesh with a record a figure, written on the GPU from the same clip,
rate, offset and blend, as an internal instance that follows the crowd's own: layers, shadows, transform, range. A
figure drawn as a card has no bones posed.

**Compatibility** has no compute: the crowd's figures are picked on the CPU already, and those past the switch go to the
cards' list. The mesh can't dither there (its material is anyone's), so the card fades in over it, and the mesh goes when the
card is whole.

**Path tracing** keeps the mesh at its lowest LODs: the cards face the camera, and rays come from everywhere. Reflection
probes and views without per-figure ranges keep the mesh too; while a probe is being rendered, every figure's bones are posed.

**Exports.** The cards' shader is made at run time, so the shader baker takes it from every `AnimatedImpostor` it exports: a first
launch then compiles none of it (10 scene shader variants fewer in a small Mobile project).

**Not for**: a crowd of fewer than 64 figures (culled whole, drawn as meshes), an instance with a `material_override` (the card shows
the baked look), animations that a shader makes.

**A choice per crowd.** The import bakes cards only when asked (`crowd_animation/impostor`): a crowd of already simple figures may
draw faster without them.

## Switching it on

1. Select the model in the FileSystem dock, **Import > Advanced**. On its skinned mesh turn on **Crowd Animation > Bake**, give it a
   save path (`res://walker_crowd.res`) and turn on **Impostor**.
2. The crowd's material needs **Transform > Use Particle Trails**, as for every animated `MultiMesh`: in the same dialog, give the
   material an external file, then tick it there. Without it the figures don't move and the change to cards leaves a gap. Characters
   with a `Skeleton3D` draw the same with it.
3. Fill the `MultiMesh`:

   ```gdscript
   var crowd := MultiMesh.new()
   crowd.mesh = walker_mesh # The mesh of the imported scene.
   crowd.baked_animation = load("res://walker_crowd.res")
   crowd.set_animated_instance_count(1000) # At least 64, or all stay meshes.
   for i in 1000:
       crowd.set_animated_instance(i, places[i], 0, randf() * 2.0)
   $MultiMeshInstance3D.multimesh = crowd
   ```

4. `crowd.get_impostor_distance()` says from how many metres the figures are cards. `rendering/mesh_lod/lod_change/crowd_impostor_pixels`
   moves that for all crowds, `crowd.impostor_pixels` for one (0: off, to compare).

## Checked (28 Dec 2026, software drivers: counts and pictures, no times)

**Why 16 pixels.** The error of cards and of the mesh as it is drawn (one sample a pixel), against the mesh drawn with nine times
the pixels, over the picture of a crowd whose nearest figures are that tall (`--height`, `--impostor=off` and `1000`; RMSE of 255):

| nearest figure | mesh | cards |
|---|---|---|
| 40 px | 7.1 | 9.7 |
| 32 px | 6.7 | 8.3 |
| 24 px | 6.0 | 6.9 |
| 16 px | 5.7 | 5.5 |

At 16 a card is no farther from the truth than the mesh, so the change over costs no picture. On the three renderers
a crowd of 1,600 whose nearest figures are 24 pixels tall is then as bright as without cards within 0.1 percent.

`docs/bench/crowds` with 71 x 71 figures of 2,916 triangles, nearest 40 pixels tall, 1280 x 720, default settings:

| Mobile, a frame | without | cards from 16 px (default) |
|---|---|---|
| camera triangles | 1,509,174 | 887,476 |
| shadow triangles | 3,334,294 | 2,072,412 |
| figures whose bones are written | 5,041 | 1,716 |
| bone data written | 3.63 MB | 1.24 MB |

With cards from 32 pixels the camera's fall to 162,582.

- Brightness, in linear light, against the mesh drawn with nine times the pixels: within 6 percent in every band of the
  picture; the farthest rows are nearer to it than the mesh with one sample a pixel is. In `states.tscn`, whole pictures are within 1 percent
  on the three renderers, in the sun and beside a lamp.
- `states.tscn` has 23 cases with cards: an impostor baked again while it is drawn, the first frame of a crowd, a project's own card shader, a lamp, colours on some surfaces, a parallel camera, figures and nodes of other
  sizes, fewer figures, a crowd that jumps away, off and on, saved and loaded, the project's size changed while running, a material of its own, under 64 figures, a range of
  its own.
- Path traced, the picture is the same to the byte with and without an impostor. So is a mirror under a live probe.
- The pictures of three clips are 8.9 MB, and take about 4 s to bake on four processor cores. The octagons are 57 percent
  figure: a card alone draws 1.75 pixels for each it keeps.

## RTX 4090 (28 Dec 2026): not settled

Two runs, both held at 5.75 ms a frame, so the card waited and lowered its clock, by another amount in each row. **Neither run
gives a saving or a loss to quote**, on either renderer.

- 5,041 figures, nearest 40 pixels tall, without cards and with them from 32 pixels, GPU ms: Mobile 1.68 and 1.17, Forward+ 1.46
  and 1.86. Clocks read once in ten seconds or so: Mobile 675 to 780 MHz without and 645 to 1,200 with; Forward+ 1,380 to 1,845 and
  1,200 to 1,500.
- 20,164 figures on Forward+, every pass timed: 1.85 without cards, 1.48 from 16 pixels, 1.17 from 32. The passes that no
  crowd changes (depth pyramid, contact shadows, tone mapping) took 1.3 to 1.4 times as long at 16 and 1.5 to 1.7 at 32, so at one clock
  the cards should save more than that. In both runs moving crowds lacked most of their sun shadow on Forward+
  (shadow-caching.md, "crowds in one pass"), so the shadow pass there says nothing.

`docs/bench/phone_crowds` there, Mobile, no shadows, figures 20 pixels tall: cards 0.20 ms, a 54-triangle mesh 0.26, the full
mesh with its levels 0.67. At 10 pixels 0.15, 0.24 and 0.57. Its clock moved too (435 to 1,545 MHz over the run).

`docs/bench/crowds/main.gd --impostor=off,16,32 --laps=6 --load=12` settles it: the sizes in turn in one launch, beside work
that never changes, which keeps the clock up and shows whether it held.

## Galaxy S25 and A35 (29 Dec 2026)

`docs/bench/phone_crowds`, Mobile, 720 lines, 5,000 figures, all of them cards, against the full mesh with its levels and against a
54-triangle mesh. Two rounds. Every check passed on both phones; the cards were 1.01 times as bright as the mesh in the sun and 0.999 beside a lamp.

Frames a second on the A35 (Mali-G68), both rounds. Its screen shows whole steps, so 40 may hide a faster crowd:

| nearest figures | full mesh | 54 triangles | cards |
| --- | --- | --- | --- |
| 40 px | 23, 24 | 40, 40 | 40, 40 |
| 20 px | 22, 30 | 40, 40 | 39, 34 |
| 10 px | 40, 40 | 40, 40 | 39, 40 |
| 20 px, sun shadows | 24, 24 | 40, 30 | 40, 26 |

- **From 20 pixels up the cards beat the full mesh** in every round there, by little in the second one with shadows. They do not beat the
  54-triangle mesh.
- The S25 (Adreno 830) held its screen's 120 in every row, so its frame rates show no difference.
- **GPU times of this run don't rank the ways.** Both phones waited for the screen, and a chip that waits lowers its clock. The S25 shows
  it: cards took 5.7 ms without shadows and 4.4 with them, which is more work.
- Cards posed no figure; the meshes posed 2,800 to 4,100 a frame.
- Baking the impostor took 198 ms on the S25 and 554 on the A35; it holds 34.7 MB.

`crowd_impostor_pixels` stays at 16: nothing here asks for a smaller size, and a larger one would show.
The scene now ends with two rounds beside constant work, whose GPU times can be compared; they haven't run on a phone.

## Open: from which size it pays

`docs/bench/phone_crowds` draws 5,000 figures as cards, as a 54-triangle mesh and as the full mesh with its levels, in turn, at 40, 20 and 10
pixels, with and without the sun's shadows. A software driver draws the 54-triangle figures faster than the cards (its
texture reads and late depth tests are dear), which says nothing about a phone or a graphics card. The rounds beside constant
work, on phones and a desktop card, decide whether `crowd_impostor_pixels` moves from 16.
