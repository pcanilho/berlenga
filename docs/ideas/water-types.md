# Measured water types (murky swamp and river water)

GTA VI gap backlog item 1 (gta6-gap-backlog.md, "Murky swamp and river water"): inland and swamp water that is
opaque and brown within decimetres, while the open sea stays clear. The water medium (water.md steps 1, 1b, 3a) and
the suspended load from the world (water_sediment.h, the WorldWater sediment field) already existed. What was
missing was a measured set of water types to pick from: every body shipped with the sea's or a guessed river's
coefficients.

## Research (latest first)

- **Williamson and Hollins 2022**, "Measured IOPs of Jerlov water types" (Appl. Opt. 61; Dstl dataset on figshare,
  Open Government Licence v3.0): the newest measured set. Absorption a and scattering b, 412 to 715 nm, averaged
  over campaigns sorted into Jerlov's types (IA, IB, II, III, 1C, 3C, 5C; 7C and 9C too sparse to publish). This is
  the primary source for the sea types.
- **Solonenko and Mobley 2015**, "Inherent optical properties of Jerlov water types" (Appl. Opt. 54:5392): the
  modelled table the 2022 paper measured against. Background only, since measured data now exists.
- **Remote Sensing 16:613 (2024)**, in situ CDOM in the Rio Negro basin: main stem a_CDOM(440) mean 8.97 per m
  (6.1 to 10.6), tributaries up to 18.8 (the Curicuriari), slope about 0.015 per nm, suspended solids about 5 mg/L.
  The newest measured blackwater source found. No Florida swamp table with a_CDOM(440) in an open source was found
  (Everglades studies report DOC, fluorescence or plots only); the Curicuriari stands in for blackwater swamp.
- **Gall, Davies-Colley and Merrilees 2013** (L&O 58:443): Blue Lake (Nelson Lakes, NZ), black-disc sighting range
  70 to 80 m against about 80 m for optically pure water; Te Waikoropupu Springs 63 m (NIWA monitoring).
- **Davies-Colley 1988; Zaneveld and Pegau 2003**: the black-disc sighting range y = 4.8 / c, the field measure the
  types are checked against.
- **Engines.** Unreal's Single Layer Water takes absorption, scattering and phase g per metre (the same three
  inputs as ours) and ships no measured presets; Crest 5 (Unity) has per-body volume colours, artistic. No shipped
  engine found with measured water types, so the parameterisation follows Unreal and the data follows the optics
  literature.

## What is built

- `water_types.h`: ten types (Custom plus nine), each an absorption and scattering per metre in the shader's three
  channels, the phase mean cosine (0.90, Petzold with pure water's share: water-parameters.md) and the sighting range.
- `water_type` on PhysXWaterSurface3D (sea, lakes) and PhysXRiver3D (and its falls): writes the type into the
  material's `pathtraced_absorption`, `pathtraced_scattering`, `pathtraced_scattering_anisotropy`. Raster's clear
  water and underwater view read the same uniforms, so both renderers change together. Custom (0, the default) leaves
  the material alone: no default image changes.
- `get_water_sighting_range()`: the type's sighting range in metres, for game logic (how far a diver or a fish sees).
- The suspended load (WorldWater sediment, flood runoff, debris flows) still adds on top of the type.
- `tools/water/water_types.py` generates the table from the spectra in `tools/water/data/`; `--check` prints the
  sighting ranges.

| Type | Absorption r, g, b (per m) | Scattering r, g, b (per m) | Sighting | Source |
|---|---|---|---|---|
| Open ocean | 0.206, 0.065, 0.040 | 0.118, 0.124, 0.135 | 25.6 m | Jerlov IB, Williamson and Hollins 2022 |
| Ocean | 0.212, 0.073, 0.062 | 0.171, 0.178, 0.195 | 19.3 m | Jerlov II |
| Productive ocean | 0.226, 0.092, 0.110 | 0.279, 0.289, 0.309 | 12.8 m | Jerlov III |
| Clear coastal | 0.236, 0.106, 0.146 | 0.417, 0.430, 0.455 | 9.1 m | Jerlov 1C |
| Coastal | 0.260, 0.137, 0.197 | 0.629, 0.649, 0.686 | 6.2 m | Jerlov 3C |
| Turbid coastal | 0.287, 0.173, 0.312 | 1.164, 1.201, 1.268 | 3.6 m | Jerlov 5C |
| Clear spring | 0.201, 0.057, 0.023 | 0.004, 0.005, 0.007 | 75 m | Blue Lake fit, a_CDOM(440) 0.016 |
| Tannin river | 1.022, 1.819, 5.289 | 1.001, 1.002, 1.004 | 1.7 m | Rio Negro main stem |
| Blackwater swamp | 1.701, 3.162, 9.228 | 1.001, 1.002, 1.004 | 1.0 m | Curicuriari |

## Method

- Spectra: the sea types are Williamson and Hollins' total a and b (water included). Inland types are pure water
  (Pope and Fry 1997 absorption, Morel 1974 scattering, fresh water 0.77 of sea water) plus humic matter
  a_CDOM(440) exp(-0.015 (lambda - 440)), plus the engine's mineral load at the measured suspended solids (5 mg/L,
  water_sediment.h coefficients, added in RGB) so a preset and a flood carrying the same silt look alike.
- Reduction to RGB as water-parameters.md: CIE 1931 (Wyman, Sloan and Shirley 2013 fit) under 6504 K, linear sRGB
  with the negative lobes clipped (a channel counts only the wavelengths it responds to), over a 2 m path. This
  reproduces the documented pure water floor exactly (0.198, 0.053, 0.0088 per m).
- Clear spring: what pure water lacks of Blue Lake's 75 m attenuation, c(550) = 4.8 / 75, goes half to humic matter
  and half to fine particles.
- Check: sighting range 4.8 / c(550). Pure water comes out at 83 m against the measured 80 m; Blue Lake 75 m by
  construction; the Rio Negro 1.7 m (its Secchi depth runs about 1 to 1.5 m, and Secchi sits below black-disc range).

## Cost

None in either renderer: a type only changes three uniforms the shaders already read. The path tracer's
scattering cap (water.md) bounds dense types.

## Not yet

- A measured swamp from Florida (no open a_CDOM(440) table found); a eutrophic green lake (Taihu's a_CDOM(440) is
  0.45 per m, J. Limnol. 2013, but no open table pairs it with chlorophyll and scattering).
- Oasis springs keep their own values (unchanged image); Clear spring is the measured candidate if Paulo wants it.
- River default coefficients remain the unsourced 0.6, 0.14, 0.10 (water-parameters.md gap); Tannin river is the
  measured alternative.
