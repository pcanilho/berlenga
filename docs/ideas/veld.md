# Veld: what a node-based terrain tool has that we lack

Research note, 3 Dec 2026. Light pass over Veld (BPeakyy, itch.io, v1.1.0, published 1 Dec 2026), a free
Windows terrain generator. Sources: the store page and its two devlog posts
(https://veldstudio.itch.io/veld, /devlog/1821136, /devlog/1825143). The tool is closed source and two days old;
nothing below is read from its code, and it publishes no algorithms, papers or talks.

## What it is

- A node graph (56 nodes): generators for mountains, canyons, dunes and islands, erosion to cut valleys and gullies,
  then paint and sculpt on top. Every node stays editable, so a change upstream re-runs the graph (non-destructive,
  the World Machine and Gaea model already surveyed in `terrain-generation.md`).
- Roads, rivers and flattened building plots are drawn by hand, not grown.
- 3D view plus a 2D top-down view while editing.
- Six biome presets or hand-picked colours; stylized and low-poly looks.
- Six tutorials and ten templates meant to be taken apart.
- Export presets for Unreal, Unity, Godot, Blender, Roblox: heightmap or mesh plus colour and texture maps. Up to
  4096 x 4096 samples; the author advises working small and building large at the end.
- v1.1: a cinematics sequencer (keyframed shots), a compositing node graph for post effects, volumetric clouds. The
  aim is portfolio renders without leaving the tool.
- OpenGL 3.3, with OpenGL 4.3 compute for speed-ups.

## Ideas worth taking

1. **Imported heightmap as the generator's base** (owner: terrain). Today an outside heightmap (Gaea, World
   Machine, Houdini, Veld) can only feed `Landscape3D.height_image`, which shows it but loses everything
   `TerrainGenerator3D` derives: drainage area, the river network and `build_river_paths`, geology, sediment,
   talus and the data maps that vegetation, rocks and ground read. A `base_height_map` input (16-bit PNG, EXR, RAW)
   that skips uplift and stream power, then runs the derived passes (flow routing with depression filling, rivers,
   geology, tile erosion, detail) on the imported relief, would let a studio keep its terrain tool and still get
   our downstream systems. `terrain.md` already said "import first" for authoring; this is the piece still missing.
   Imported maps have pits, so routing needs the Priority-Flood filling (Barnes et al. 2014) already in use.
2. **Shot sequencer for stills and clips** (owner: editor, with docs). Docs heroes and sliders are shot by bench
   scripts with camera arguments. A saved list of keyframed camera shots in the scene (an `AnimationPlayer` track on
   a `Camera3D` is enough, rendered by Movie Maker with `--fixed-fps`) would make a hero re-renderable after an
   engine change by name, and the same shot gives the raster and path-traced pair at 100% crop. Unreal's Sequencer
   and Unity's Timeline are the established form; Godot already has the parts, so this is wiring and a naming
   convention, not a new system.
3. **Top-down map view** (owner: editor). On a 44 km world, painting biome, sea, uplift and mask channels from the
   3D view is slow. A 2D orthographic map of the generator's grid with its data maps as toggleable layers (rivers,
   drainage, geology, biome, painted masks), where the mask painter's strokes also land, is what Veld, Gaea and
   World Machine all give. It would reuse the mask painter's undo and tile writes.
4. **Templates to take apart** (owner: docs). Veld pairs each feature with a template scene. The planned bamboo
   meadow how-to is one; a few more small scenes (a river valley, a coast, a snowy ridge), each wiring one system
   with real settings, would serve the docs site's how-to pages better than prose alone.

## What we already do as well or better

- Erosion: stream power on a coarse global grid, the Johansen erosion filter, multi-scale and tile droplet erosion,
  glacial and coastal passes, against an unnamed "erosion" node.
- Rivers are grown from drainage with hydraulic geometry widths and become `PhysXRiver3D` channels; Veld draws them.
- Roads and plots: `TerrainDeformer3D` brushes, re-applied after every regeneration.
- Non-destructive edits: the generator plus `TerrainSculptLayer3D` and brush layers is an edit-layer stack, so a
  graph adds little beyond what properties already give.
- Biomes from a climate recipe and painted biome maps rather than colour presets.
- Clouds, post (ColorTransferGrade, natural vignetting, Godot's Compositor) and path-traced rendering in the engine
  itself, so there is no export step to replace.
- Scale: one world far beyond 4096 x 4096 samples, with streaming.

## Not taking

- A general terrain node graph: a large editor (graph UI, caching, invalidation) for authoring we already reach
  with typed properties and brushes; Gaea and World Machine remain the answer for users who want one, which idea 1
  serves.
- Stylized and low-poly looks, multi-engine export presets, and in-app feedback: outside the fork's purpose.
