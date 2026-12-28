# <picture><source media="(prefers-color-scheme: dark)" srcset="docs/media/berlenga-lockup-light-text.svg"><img src="docs/media/berlenga-lockup-dark-text.svg" height="48" alt="Berlenga"></picture>

[![Release](https://github.com/pcanilho/berlenga/actions/workflows/release.yml/badge.svg)](https://github.com/pcanilho/berlenga/actions/workflows/release.yml) [![CodeQL](https://github.com/pcanilho/berlenga/actions/workflows/codeql.yml/badge.svg)](https://github.com/pcanilho/berlenga/actions/workflows/codeql.yml) [![Latest release](https://img.shields.io/github/v/release/pcanilho/berlenga?label=latest)](https://github.com/pcanilho/berlenga/releases/latest)

Path traced, procedural, weathered. A game engine for natural worlds, from desktop to phone. It works with Godot 4.8 projects.

Vulkan path tracing with DLSS Ray Reconstruction. Procedural terrain, vegetation and rock, with editor tools for huge worlds, plus a simulated world where weather, water, fire, snow and ground act on each other, with PhysX physics. Based on [NVIDIA-RTX/godot](https://github.com/NVIDIA-RTX/godot).

**[Download](https://github.com/pcanilho/berlenga/releases/latest):** Windows (Ray Reconstruction: add NVIDIA's DLSS, Streamline and Reflex DLLs (Streamline 2.14.16 release) next to the exe; frame generation: also DLSS-G's), Linux x86_64/arm64 (no Ray Reconstruction), macOS (raster only, PhysX on the CPU); export templates for Windows and Linux with PhysX and for Android, macOS and iOS with PhysX (CPU) (install the `.tpz` from Manage Export Templates). **Docs:** [berlenga.dev](https://berlenga.dev/). **Changes:** [CHANGELOG.md](CHANGELOG.md). **Versions:** [docs/RELEASES.md](docs/RELEASES.md).

**Coming from Godot:** Godot 4 projects, GDScript, addons and GDExtensions carry over as to Godot 4.8 (one-way once saved; a project that uses Berlenga's own features won't open the same way in Godot); no C#. Path tracing is off until turned on, so a plain project renders as in Godot. [Details](https://berlenga.dev/getting-started/#coming-from-godot).

![1024 street lamps: NVIDIA-RTX/godot on the left keeps 64 of them, Berlenga on the right lights them all](docs/media/many-lights.jpg)

*1024 lights, 16 samples per pixel. Left: NVIDIA-RTX/godot. Right: Berlenga. Images are raw path tracer output, mostly CPU-rendered, without denoiser or Ray Reconstruction.*

## At a glance

**Rendering**

- **[Lighting](https://berlenga.dev/features/lighting/)**: thousands of path-traced lights, emissive surfaces as lights, and light caching and reuse; SDFGI bounced light and screen-space ambient occlusion on Mobile too; smoke shadows.
- **[Materials](https://berlenga.dev/features/materials/)**: clearcoat, back lighting, thin-glass transmission, subsurface scattering, wet skin; textures filter like raster; six-way lit smoke.
- **[Exposure](https://berlenga.dev/features/exposure/)**: histogram metering, dark-scene key, local exposure.
- **[DLSS Ray Reconstruction](https://berlenga.dev/features/dlss-ray-reconstruction/)**: DLSS 4.5 Ray Reconstruction; pixel antialiasing when it is off; DLSS frame generation, 2x to 4x, with the UI kept out of generated frames (setting, off by default).

**World**

- **[Level design](https://berlenga.dev/features/level-design/)**: how the world systems are set up in the editor: nodes, curves, brush nodes and painted maps.
- **[Terrain](https://berlenga.dev/features/terrain/)**: mountain ranges raised and eroded per seed, with rivers, coasts, lakes, ground material and prints, or built from survey data.
- **[Prints, mud and sand](https://berlenga.dev/features/ground/)**: prints, ruts and tracks in soft ground; vehicles in mud and water; mud, frozen and cracked ground; sand; street decals.
- **[Rocks](https://berlenga.dev/features/rocks/)**: rocks broken along their rock type's joints and weathered, placed by the process that put them there.
- **[Rock types](https://berlenga.dev/features/rock-types/)**: every rock type, stone form and rock landform the generators make.
- **[Water](https://berlenga.dev/features/water/)**: refraction, caustics, water types, open and storm seas, shore waves, rivers, waterfalls, floods, light shafts and bubbles; on Android and iOS too.
- **[Rivers and currents](https://berlenga.dev/features/rivers/)**: rivers, currents, white water, waterfalls, floods and live water that fills and drains.
- **[Vegetation](https://berlenga.dev/features/vegetation/)**: plants placed by habitat from terrain maps: grass, meadows, forest floor and wetland, in the wind.
- **[Trees](https://berlenga.dev/features/trees/)**: sixty-two tree and shrub species grown by light competition, with stands, seasons, old trees and wind.
- **[Plant species](https://berlenga.dev/features/plant-species/)**: every tree, shrub, plant, moss and fungus the generators grow, by habitat.
- **[Habitats](https://berlenga.dev/features/habitats/)**: the forests, open ground, water, sky and weather the world systems make.
- **[Snow](https://berlenga.dev/features/snow/)**: a snowpack from the weather that falls, settles, melts, slides and drifts, with tracks and cornices.
- **[Weather](https://berlenga.dev/features/weather/)**: one weather map for wind, storms, rain, wet surfaces and puddles, driving water, cloth and hair; volumetric fog on Mobile too.
- **[Sky and clouds](https://berlenga.dev/features/sky-and-clouds/)**: sun, moon and stars by date and place, a scattering atmosphere, and clouds from the weather map.

**Simulation**

- **[Physics (PhysX 5)](https://berlenga.dev/features/physics/)**: PhysX 5 alongside Jolt: cloth, tearing, destruction, path-traced smoke, lit smoke in raster.
- **[Hair](https://berlenga.dev/features/hair/)**: fibre shading, strand grooms, TressFX strand simulation with body collision.

**Engine**

- **[Open worlds](https://berlenga.dev/features/open-worlds/)**: streamed ground, plants and rocks, far forms, culling and path tracing at scale.
- **[Quality and performance](https://berlenga.dev/features/quality-and-performance/)**: quality levels, background shader compiles, a boot splash with loading progress, long stills, phone haptics and audio sessions, and engine fixes.

Every feature with its setting and images: [features](https://berlenga.dev/features/).

## References

Code: [NVIDIA-RTX/godot](https://github.com/NVIDIA-RTX/godot) (path tracer, DLSS); [uno1982/godot](https://github.com/uno1982/godot) `feature/physx5-module` (Wild Ox Studios, MIT); [NVIDIA-Omniverse/PhysX](https://github.com/NVIDIA-Omniverse/PhysX) (BSD-3-Clause); [GPUOpen-Effects/TressFX](https://github.com/GPUOpen-Effects/TressFX) (AMD, MIT; strand hair simulation and rendering); [valence-engine-rtx](https://github.com/Rman887/valence-engine-rtx) (camera-relative tracing, ray offset, persistent instance slots, opacity micromap bake); [nvpro-samples/vk_forest_ray_tracing](https://github.com/nvpro-samples/vk_forest_ray_tracing) (NVIDIA, Apache-2.0; ommlod, the plants' OBB-tree ray cards); [BinomialLLC/basis_universal](https://github.com/BinomialLLC/basis_universal) 2.5 (Binomial LLC, Apache-2.0; bc7f, the run-time BC7 encoder). Showcase art: [Poly Haven](https://polyhaven.com) (CC0; wooden bucket by James Ray Cock, mossy rocks by Kless Gyzen, dry branches by Rico Cilliers, tiles, plaster, metal plate, forest and burned ground; ground layer scans Dark Rock 02 by Amal Kumar, Rocks Ground 02 by Rob Tuytel, Forest Ground 06 and Sand 03 by Charlotte Baglioni, Gravelly Sand by Dario Barresi; overlay scans Rock Face 03 by Dario Barresi and Rico Cilliers, Rock Surface by Amal Kumar, Dry Ground 01 and Brown Mud 02 by Rob Tuytel, Mud Cracked Dry Riverbed 002 by Dario Barresi and Dimitrios Savva, Coast Sand 04 by Rob Tuytel and Dario Barresi, Excavated Soil Wall by Amal Kumar, Dirt Floor by eye-candy.xyz, River Small Rocks by Rob Tuytel and Rico Cilliers, Burned Ground 01 by Rob Tuytel; stone scans Rock Boulder Dry by Dimitrios Savva and Rico Cilliers and Tiger Rock by Dario Barresi; forest floor scans Dry Decay Leaves by Amal Kumar and Forest Ground 03 by Rob Tuytel; bark scans Japanese Sycamore, Japanese Zelkova Bark and Sakura Bark by Charlotte Baglioni, Pine Bark by Dimitrios Savva; snow grain scan Snow 02 by Rob Tuytel; street crack decals cut from Asphalt 02 by Rob Tuytel); [ambientCG](https://ambientcg.com) (CC0; Grass 001, the straw cover's detail; Moss 002, the forest floor's moss; Bark 002, 003, 004, 007, 010, 011 and 012, the trees' bark detail; Wood 059, weathered deadwood; Leaf Set 001, 004, 005, 009, 010, 013, 014, 016, 022, 023 and 024, the trees' scanned leaves; Asphalt Damage 001, Chewing Gum 001 and Manhole Cover 009, street decals); [ShareTextures](https://www.sharetextures.com) (CC0; Decals 10, 11, 13, 16, 18 and 19 by M. Tolga Arslan, the street decals' oil and grime masks). Data: [Yale Bright Star Catalogue](http://tdc-www.harvard.edu/catalogs/bsc5.html), 5th ed. (Hoffleit and Warren, public domain; the night sky's stars). Papers: [docs/REFERENCES.md](docs/REFERENCES.md). Research notes: [docs/ideas](docs/ideas).

## License

Berlenga's own files are [MPL 2.0](LICENSE-MPL-2.0.txt): anyone may use, change and sell them, and games built with Berlenga may use any license, but changes to these files must stay open under MPL 2.0. Godot code, including files Berlenga changed, stays [MIT](LICENSE.txt). Which files are which: [COPYRIGHT.txt](COPYRIGHT.txt). Credits: [NOTICE.md](NOTICE.md). The Berlenga name and logo are not licensed: [TRADEMARKS.md](TRADEMARKS.md). Third-party licenses in `thirdparty/` and `COPYRIGHT.txt`; NVIDIA binaries under NVIDIA's terms. Build and docs: [godotengine/godot](https://github.com/godotengine/godot), [docs.godotengine.org](https://docs.godotengine.org).

Berlenga is an independent fork and is not affiliated with or endorsed by the Godot Foundation.
