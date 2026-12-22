# Wet skin: rain on a body and a waterline after wading

GTA VI gap backlog item 3 (gta6-gap-backlog.md, "Wet characters"): skin glistens in rain and carries a waterline
after wading or swimming, then dries. Clothes already soak (physx.md, ClothWetness: rain, wading, Penman drying,
tide line in raster and PT) and hair soaks in rain (hair.md 2o). Skin had no wetness path.

## Research (latest first)

- **Shipped games.** No 2024 to 2026 talk on wet skin was found. GTA V/VI and RDR2 publish nothing (Rockstar).
  Naughty Dog's "Technical Art of Uncharted 4" (SIGGRAPH 2016) has one wetness function for the world: wetness and
  porosity, darkening toward the squared base colour, smooth film zones; painted masks, not gameplay. An Unreal 5
  character submersion shader (tech-art blog "Fun with tech art pt 1", 2024) unwraps the mesh into a render target
  each frame and fades it; costlier than needed when the waterline is one height.
- **Physics of wet surfaces.** Jensen, Legakis and Dorsey 1999 (Rendering of Wet Materials): a wet surface is a
  thin water layer over the material; Lagarde 2013 (Water drop 3b): porous surfaces darken, non-porous ones keep their
  colour and gain a film or drops. Our BaseMaterial3D wetness is Lagarde's (material-wetness.md).
- **Skin's own data.**
  - Water held after immersion: 5.2 to 6.9 uL/cm2 on hands and feet, 1.1 to 7.1 by pipette (Gujral, Proctor, Su
    and Fedoruk 2011, Risk Analysis 31:1271). Used: 0.06 kg/m2.
  - Skin is hydrophobic: water contact angle 80 to 110 degrees (Ginn, Noyes and Jungermann 1968), 113 on the wrist
    (Beilstein J. Nanotechnol. 5:147, 2014). So water stands on skin as drops, not a film: the same spherical caps
    of about 100 degrees that rain_surface_beads() draws on leaves.
  - Drying: evaporation from the warm skin, Penman's wind function with the vapour pressure at the skin (about 33 C
    at rest) against the air's. The worn cloth uses the same function at the air's temperature.

## What is built

- **BaseMaterial3D `wetness_body`** (Wetness group, off by default): the instance uniform `body_wet` (slot 15: x the
  rain's water, y the waterline's world height, z the band's water). Below a waterline that wavers by about a
  centimetre the band's water, above it the rain's. Where the body's water leads, faces turned down are wet too (a body
  holds water on every side, unlike a wall in rain). Lagarde's darkening and smoothing as before (porosity about 0.15
  for skin: darkens little), plus drops through rain_surface_beads() on all but the steepest undersides. Raster and the
  path tracer run the same lines (`body_wet_at()` in raytracing_rain_inc.glsl, shared as text with the raster).
- **PhysXSkinWetness3D** (child of a character): ClothWetness with skin's figures (capacity 0.06 kg/m2, one face,
  skin temperature, no falling-rate period: drops evaporate at the open-water rate until gone). Rain with a roof ray
  and an upright figure's catch; wading from the water contract's height; `soak_to()`, `dry()`, `wetness`. It writes
  `body_wet` on every GeometryInstance3D under `body_root` when the state changes.
- Path tracing reads slot 15 through the TLAS entry's instance uniform offset, as wetness_moving does; its shader
  branch shares the moving-surface elision bit, so scenes without either pay nothing.

## Check numbers

- Soaked skin, still air, 15 C, 70%: deficit = 50.3 - 0.7 x 17.0 = 38.4 hPa; evaporation 0.26 x 38.4 / 86400 =
  1.16e-4 kg/m2/s; 0.06 kg/m2 dries in about 9 minutes. With a 3 m/s wind, 2.6 times faster (about 3.5 min).
- Bench: docs/bench/wetness `--skin` (spheres with skin's material, half soaked to a waterline, half rain-wet),
  raster against path tracing at 100% crop.

## Cost

Raster: a few ALU and one bead lookup on body materials only. PT: one instance-uniform read and the same, behind the
material bit; nothing for scenes without body materials (elided). CPU: one AABB merge per mesh and one contract query
per character per physics tick.

## Not yet

- Sweat (the w slot is free for it): exertion and heat, same drops.
- Hair from immersion (hair.md 2o reads rain only): PhysXSkinWetness3D could feed the hair its band.
- Drips running down from the waterline (Lagarde's flow maps; the wall streaks' rain_wall_streaks() is the start).
