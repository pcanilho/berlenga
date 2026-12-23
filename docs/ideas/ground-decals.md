# Ground decals: grime, stains, cracks and covers by where they gather (22 Dec, visual gap backlog)

Streets in the newest open worlds read as used because the marks on them follow traffic: an oily strip down each lane
darkening at the lights, tyre marks and cracks in the wheel paths, dirt against the kerbs, grates in the gutters. Ours had
the relief (RoadRelief3D: ruts, patches, potholes, inlets) and the water in it, but a clean surface between.

## Research (latest first)

- Shipped work: open worlds place street decals by hand or with procedural tools over road layouts; no 2024-2026 talk
  found publishes the rules for where marks gather, so they come from road engineering and street cleaning data.
- Drips: motorcycle manuals warn of "the oily strip in the center of the lane", which "collects drippings from cars",
  is "usually no more than 2 feet wide" and builds up "at busy intersections or tollbooths" (Oregon DMV Motorcycle
  Manual, section 5).
- Wheel paths: fatigue cracking occurs "in areas subjected to repeated traffic loadings (wheel paths)"; longitudinal
  cracking runs in and between wheel paths and along paving joints (FHWA Distress Identification Manual for the
  LTPP, FHWA-RD-03-031).
- Kerb dirt: at bus stops with no parking in six cities, 90% of the street solids lay within one foot (0.3 m) of the
  kerb (Sartor and Boyd 1972, EPA); on residential San Jose streets with parked cars, 58 to 73% lay within two feet
  (Pitt 1979). Both as cited by Sutherland (StormCon 2009).
- Raster and path tracing: Godot's clustered Decal nodes; the fork's path tracer projects the same decals from its
  decal acceleration structure, so one set of nodes serves both.
- Free textures (CC0): ambientCG's Decal category (AsphaltDamage001, a repair patch rather than cracks;
  ManholeCover001 to 011, all round or rectangular covers, no slotted gully grate; ChewingGum001/002; TireTracks001,
  opaque sand, unused) and ShareTextures' decals (masks, normals and gloss, no colour). No CC0 crack or oil stain
  decal found, so the cracks are cut from Poly Haven's Asphalt 02 scan (Rob Tuytel, 3 m) by
  tools/ground/derive_crack_decals.py, and oil and grime take ShareTextures' masks with measured colours.

## What we build

`GroundDecalScatter3D`, a child of a `RoadRelief3D`, with an array of `GroundDecalSet` resources (textures, size range,
density, placement):

| Placement | Line | Across | Source |
|---|---|---|---|
| Lane centre | each lane's centre | normal, sigma 0.15 m (the 0.6 m strip within two sigma) | Oregon DMV |
| Wheel paths | each lane's two ruts (the road's own wheel paths, wander included) | normal, sigma 0.1 m | FHWA LTPP |
| Kerb | both kerbs | exponential from the kerb: 0.13 m (90% in 0.3 m), 0.5 m with `parked_kerbs` (70% in 0.6 m) | Sartor and Boyd; Pitt |
| Lane joints | between lanes | normal, sigma 0.03 m | FHWA LTPP |
| Anywhere | the carriageway | uniform | |
| Inlets | each built storm inlet | one grate-sized decal on it | |

Along each line the marks are a seeded Poisson process (`density` per 100 m, or per 100 m2 anywhere), thinned to a
`stop_boost` times denser rate over the last `stop_zone` metres before the end each lane heads for (right- or
left-hand traffic), and scaled by the road's traffic with `traffic_weight`. Same street, same marks. Decals fade out
from `fade_begin` (40 m) over 15 m.

Cost: Godot's clustered decals cost per pixel per overlapping decal. A 100 m street at the densities in the example
sets places about 150 decals, a few per screen tile near the camera. That should sit inside the 0.3 ms budget; an
estimate until a 4090 run times it.

The node is new and opt-in; nothing changes for scenes without it. The textures are in art-src (Gitea LFS)
`ground/decals/` (CREDIT.txt there; README References): `cracks/` (11, wheel paths), `oil/` (ShareTextures 16, 18,
19 masks, albedo about 0.03 for used motor oil, glossy), `grime/` (ShareTextures 10, 11, 13, albedo about 0.09),
`patch/`, `gum/`, `cover/` (ambientCG). `docs/bench/street_water` takes them with `--decals=DIR`.

Left out: marks on pavements and in parking bays (no data on where), and decals following non-road ground.

## Test

`docs/bench/street_water/decals_test.gd` (headless): the drip strip's width, the queue boost, wheel paths, the kerb
shares with and without parking, one cover per inlet, joints, and the same marks on a rebuild.
