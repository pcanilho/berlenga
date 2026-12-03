# How-to guides and template scenes

Paulo picked this on 3 Dec 2026 from [veld.md](veld.md) item 4: small template scenes for the site's how-to pages,
following the bamboo meadow. The docs own the pages. The showcase scene and the system threads build the templates.

## Pages

A new "Guides" group at `/guides/`, listed in the side menu between Getting started and Reference. Each guide is
one page:

1. **Title and lead**: what you will build, in one sentence ("A river valley: carved terrain, a river, plants on
   its banks").
2. **Hero frame**: the finished template, 1920x1080, from its `Hero` camera.
3. **Open it**: the template's folder and how to open it. It runs in the release editor with nothing else to download.
4. **Steps**: three or four numbered steps, one per system, in the order the scene adds them. Each step has the
   node, its non-default settings with the values the template uses, and one frame from the same camera showing what
   that step adds.
5. **Change it**: three knobs, each a setting with a slider pair (low and high, same camera) and one line on what
   it does.
6. **Reference**: links to the feature entries the guide uses.

The style is the same as the feature pages: plain bullets, code for settings, no story. Each guide is under 400 words.

Order: bamboo meadow (the first, and the home page hero), river valley, coast, snowy ridge.

## What every template needs

- A standalone project in `docs/templates/<name>/` (`project.godot`, `main.tscn`). It opens in the latest release
  editor and imports in the cloud.
- Generated content and engine-built materials only. Nothing comes from Gitea LFS, and there are no game assets
  or bench props.
- One node per system, named by its role (`Terrain`, `River`, `BankPlants`, `Sun`). Every non-default setting is
  saved in the scene, so the page can list exactly what was changed.
- A `Hero` Camera3D. Also a `--step=N` switch on the run script that turns systems on in page order, and a
  `--knob=<name>=<value>` switch for the Change it pairs. All frames come from the `Hero` camera.
- Frames: the hero at 1920x1080 raster, plus a path-traced hero from the PC queue. One frame per step, and a
  low/high pair per knob, all raster, with no labels baked in.
- Small enough to place and render a still in the cloud in a few minutes.

## Templates

### River valley

- Shows: a valley cut by the terrain generator, a river running down it with banks and a gravel bar, riparian
  plants (alder, willow, reeds) on the wet banks, and a clear afternoon sun.
- Steps: terrain and valley, then the river, then the bank plants, then the light and weather.
- Knobs (the system thread picks the real settings): river discharge, how wet the ground reads for plant
  placement, and the season.
- Hero: from a low bank, looking upstream with the river curving into the distance.

### Coast

- Shows: an ocean meeting a sand beach with wind ripples, a dune line with marram grass, and a rocky headland.
- Steps: terrain and shore, then the ocean, then the sand and ground, then the dune plants and sea spray.
- Knobs: wind speed (waves and ripples), tide or water level, and how far the sea spray salts the plants.
- Hero: along the beach toward the headland, with the surf line running into haze.

### Snowy ridge

- Shows: a steep ridge with rock faces, lying snow that follows slope and wind (drifts, scoured crests),
  rimed and frosted plants below the ridge, and a low winter sun.
- Steps: terrain and ridge, then rocks, then snow, then plants and frost.
- Knobs: the date (snow amount and sun), wind (drifts and scour), and the temperature (fresh powder or crust).
- Hero: from below the ridge, looking up at the crest, with the sun low across the snow.

## Status

- Bamboo meadow: the setup exists (`VegetationSetup.make_bamboo_meadow()`). Its frames are waiting to match the
  reference.
- River valley, coast, snowy ridge: not started. The scene and system threads build them, and docs writes each
  page once its frames pass review.
