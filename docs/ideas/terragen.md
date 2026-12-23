# TerraGen: what a walkable-planet package has that we lack

Research note, 3 Dec 2026. Light pass over TerraGen (com.solla.terragen 1.0.0, a Unity Asset Store package for
Built-in, URP and HDRP, in store review), from its official forum thread
(https://discussions.unity.com/t/official-terragen-walkable-spherical-planets-oceans-clouds-space-built-in-urp-hdrp/1742751,
posts of 25 Nov to 2 Dec 2026). The thread links a trailer and four walkthrough videos; those were not watched, so
everything below is the author's own written claims. It names few algorithms and cites no papers or talks; where a
technique is named below without a source from the thread, the source is the established reference for it.

## What it is

- **Planet terrain**: a cube-sphere adaptive quadtree (each cube face is a quadtree of patches, projected onto the
  sphere; the chunked LOD of Ulrich 2002 wrapped onto a globe, as in Cozzi and Ring, *3D Engine Design for Virtual
  Globes*, 2011, and Kooima et al., "Planetary-Scale Terrain Composition", IEEE TVCG 2009). Radius 20 to 2,000 km.
  Analytic heights (mountains, domain warp, craters, an unnamed erosion) evaluated identically by a GPU compute
  path and a Burst CPU path; four-layer triplanar PBR with polar snow caps.
- **Precision**: double-precision transforms for bodies and actors, a floating origin at edit and run time, and a
  host-locked frame: inside a planet's radius of influence the planet stays at the origin and the solar system moves
  around it, with a re-latch when the player crosses into another body's sphere of influence.
- **Celestial motion**: orbits from a double-precision Kepler solver and constant-rate spin, both closed-form
  functions of one clock (`UniverseClock.Now`), never integrated. The celestial clock has its own time scale, so a
  100x orbit runs while `Time.timeScale` stays 1 and walking and contacts run at real time. The author's point:
  nothing drifts, and networked clients agree on planet positions without sending them.
- **Gravity and walking**: a radial gravity component used with Rigidbody, CharacterController or third-party
  controllers; prefabs snap to a surface grid, and neighbours share one up vector so modular walls stay aligned.
- **Collision**: `PlanetCollider` builds mesh collider tiles around the camera from the same vertices as the GPU
  render patches (async readback, Burst fallback), so the physics surface and the drawn one match. Heights can also
  be queried on the CPU without readback.
- **PlayArea**: polygon flat pads with a blended edge; one edit flattens the ground, clears trees and rocks inside
  and updates the collider.
- **Near slice**: on float reversed-Z URP cameras it lowers the near plane; elsewhere it renders 0.01 to 1 m
  cockpit and weapon geometry in a separate near pass and composites it, against a 10,000 km far plane.
- **Sky and water**: "Rayleigh/Mie scattering" with aerial scattering and planet-to-planet eclipses (model not
  named), "raymarched cumulus" volumetric clouds (ray and light step counts as the quality levers), a "spectral-wave"
  ocean (algorithm not named) with buoyancy readback, contact spray, underwater refraction and sun glint.
- **Vegetation**: deterministic compute-culled instancing of LODGroup prefabs (up to 4 LODs), SpeedTree 8 wind,
  trampling, collider proxies. Experimental and off by default: GPU ground cover, GPU terrain meshlets, meshlet
  asteroid belts.
- **Other**: automatic Low/Balanced/High tiering on mobile; transport-neutral prediction, rollback and snapshot
  primitives; starter content from Poly Haven CC0.
- **Stated limits**: one camera per planet (terrain LOD and culling follow one active camera; no split screen,
  minimap or rear-view camera yet), perspective cameras only, no biome system yet.
- **Numbers**: only mobile ones (Galaxy A54, URP, 28 to 46 fps by view); no desktop figures yet.

## Ideas worth taking

1. **Streaming and LOD follow a set of viewers, not one camera** (owner: terrain and vegetation streaming, with
   world-links). TerraGen's main stated limit is that LOD and culling track one camera, so a minimap, a security
   camera, a rear view or a cutscene camera elsewhere sees holes or coarse patches. Unreal solves this with World
   Partition streaming sources: any number of sources (the player, a teleport target being preloaded, a cinematic
   camera), each with a priority and a shape, and streaming loads their union (Epic, "World Partition" and
   `UWorldPartitionStreamingSourceComponent` docs). On a 44 km world the same need shows up for preloading a
   destination before a fast-travel or a long camera move. A small `StreamingSource3D` node (position, radius,
   priority, which systems it drives: terrain chunks and collision, vegetation tiles, rocks, PhysX regions), with the
   active camera as the default source, gives every streaming system one input. The TLAS box around the camera
   (`open-world-geometry.md`) stays per camera; this is only about what is resident and at which LOD.
2. **Sky clock as a closed-form function of one time, with its own time scale** (owner: weather, `SkyClock` in
   `day-night.md`). The plan already has a Meeus ephemeris and a time scale. TerraGen's pattern adds two rules worth
   writing into the contract before it is built: the sky state is computed from an absolute time (epoch plus
   seconds) each frame, never accumulated from frame deltas, so scrubbing, saving and loading and a networked client
   all land on the same sun and moon; and the sky's time scale is separate from `Engine.time_scale`, so a
   time-lapse never speeds up physics, cloth or animation (Meeus, *Astronomical Algorithms*, 2nd ed. 1998: every
   position there is already a function of the Julian date, ch. 7, 25, 47). Weather that does integrate (puddles,
   snow, drying) reads the sky clock's scaled time explicitly.
3. **Collision and drawn surface from the same evaluation** (owner: terrain). TerraGen builds its collider tiles
   from the render patches' own vertices so a foot never floats over or sinks into what is drawn. Our heightfield
   tiles and Landscape3D chunks both come from the generator's grid, but the drawn surface also gets detail the
   collider may not (the detail filter evaluated per point, `detail_crest`). A small bench
   that samples `WorldGround.relief_at`, the PhysX heightfield and the drawn mesh along a walk and reports the
   largest gap would say whether anything needs doing; if it does, the near collision tiles take the same detail
   pass as the near render chunks (Terrain3D's dynamic collision already builds tiles around the camera from its own
   data, `terrain.md`).
4. **Auto-pick the quality tier on first run** (owner: presets). TerraGen tiers itself on mobile. Our Low to Ultra
   ladder is picked by hand. Unreal's auto-detect runs a short synthetic CPU and GPU benchmark and maps the scores to
   scalability levels (`UGameUserSettings::RunHardwareBenchmark`, Epic "Scalability Reference"). A first-run
   bench over a fixed fly-through, timed per tier and kept in the user's settings, would pick the highest tier
   that holds the frame-rate target and never overrides a hand choice.

## Decision

Paulo picked all four (3 Dec 2026). Idea 2 is written into `SkyClock` in `day-night.md`. Ideas 1, 3 and 4 go to
their owners (streaming, terrain, presets) to plan and build with research first.

## What we already do as well or better

- Atmosphere: Hillaire's tables (EGSR 2020) with aerial perspective and Bruneton transmittance for cloud layers,
  against an unnamed Rayleigh/Mie model.
- Clouds: Nubis (Schneider 2015, 2017, 2023) shapes and Wrenninge octave multiple scattering with adaptive
  refinement (`clouds.md`), against "raymarched cumulus" with step counts.
- Ocean: inverse FFT with a JONSWAP/TMA spectrum and PhysX water and buoyancy (`water.md`), against an unnamed
  "spectral-wave" model.
- Terrain: stream power, erosion filter, rivers grown from drainage, glacial and coastal passes on a real grid,
  against analytic noise heights with an unnamed erosion term; mountains read as eroded, not as noise.
- Precision: the path tracer's relative origin (64 m grid), and PhysX measured at 1, 10 and 50 km with no drift
  or jitter at rest and about 4 mm spacing at 50 km (`physx.md`, 18 Nov); `PxScene::shiftOrigin` is the ready path
  if fine motion past 10 km ever shows it. A 44 km flat world does not need doubles or a host-locked frame.
- Depth precision: Godot has used reversed-Z since 4.3 (Godot blog, "Introducing Reverse Z", 2024), so the near
  slice composite solves a problem we do not have at our view distances.
- Flat pads: `TerrainDeformer3D` flattens fields and paths for good, and vegetation reads the deformer's masks, so
  one edit already clears and levels.
- Vegetation: GPU MultiMesh records, cluster LOD plans for the path tracer (`open-world-geometry.md`), grass with
  trampling, PhysX cloth and wind.
- Rendering: path tracing with DLSS Ray Reconstruction; TerraGen is raster only.

## Not taking

- Spherical planets: cube-sphere quadtree terrain, radial gravity, surface snapping with a shared up vector,
  orbits, eclipses, rings, black holes, orbit-to-surface descent. The open world is a flat 44 km bowl. For scale:
  on a real Earth the ground 22 km away sits about 38 m below the tangent plane (d^2 / 2R), and the far rim of a
  44 km bowl about 150 m, against peaks of about 4 km seen through haze; real geometry over tricks rules out
  bending only the drawn far terrain, since the path tracer and PhysX would disagree with it.
- Rollback and snapshot primitives and mobile tiering targets: outside the engine's scope today.
