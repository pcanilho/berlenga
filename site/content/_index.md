---
title: "Berlenga"
description: "A Godot 4 fork with Vulkan path tracing and DLSS Ray Reconstruction. Procedural terrain, vegetation and rock, with editor tools for huge worlds, plus a simulated world where weather, water, fire, snow and ground act on each other, with PhysX physics."
---

<section class="h-hero">
<div>
<h1><span>Berlenga</span></h1>
<p class="h-lead">A Godot 4 fork with path tracing, procedural natural worlds and a linked weather simulation.</p>
</div>
<div class="h-btns"><a class="btn primary" href="getting-started/#download" data-dl-hero>Download</a><a class="btn" href="getting-started/">Getting started</a><a class="btn" href="https://github.com/pcanilho/berlenga">Source</a></div>
</section>

<figure class="h-reel"><img src="media/shore-surf.jpg" alt="Breaking waves open into torn lace foam over sand ripples in the shallows" width="1100" height="619"><figcaption>Surf over sand ripples. Raw renderer output, no denoiser.</figcaption></figure>

<dl class="h-facts">
<div><dt>Based on</dt><dd>Godot 4.8-dev and <a href="https://github.com/NVIDIA-RTX/godot">NVIDIA-RTX/godot</a></dd></div>
<div><dt>Projects</dt><dd>Godot 4 projects, GDScript and addons open as they are</dd></div>
<div><dt>Platforms</dt><dd>Windows and Linux; macOS raster only</dd></div>
<div><dt>License</dt><dd><a href="license/">MPL 2.0 and MIT</a></dd></div>
</dl>

## Features

<p class="h-sub">Each feature is off or absent until you use it. A project without Berlenga nodes renders as in Godot.</p>

<div class="h-grid">
<a class="h-card wide" href="features/lighting/"><span class="h-media"><img src="media/home-lights.jpg" alt="A grid of street lamps, every one lit" loading="lazy" width="651" height="366"></span><span class="h-body"><b>Path tracing</b><span class="h-one">Vulkan path tracer with DLSS Ray Reconstruction.</span><span class="h-pts"><span>Thousands of lights</span><span>Emissive surfaces light the scene</span><span>Refraction through glass, water and ice</span></span></span></a>
<a class="h-card wide" href="features/terrain/"><span class="h-media"><img src="media/sky-clouds.jpg" alt="Cumulus over grassland and mountains" loading="lazy" width="1100" height="619"></span><span class="h-body"><b>Terrain, rock and plants</b><span class="h-one">Generated from geology, climate and plant data.</span><span class="h-pts"><span>Eroded terrain, rivers and coasts</span><span>Sixty tree species and over a hundred plants</span><span>Rock types with their own joints and weathering</span></span></span></a>
<a class="h-card" href="features/weather/"><span class="h-media"><img src="media/sand-shore.jpg" alt="Footprints in wet sand at the waterline" loading="lazy" width="1100" height="485"></span><span class="h-body"><b>Weather and water</b><span class="h-one">One weather map read by every system.</span><span class="h-pts"><span>Rain, snow, wind and seasons</span><span>Ground keeps prints and ruts</span><span>Ocean, rivers and lakes</span></span></span></a>
<a class="h-card" href="features/open-worlds/"><span class="h-media"><img src="media/home-coast.jpg" alt="A bay below a mountain range" loading="lazy" width="814" height="458"></span><span class="h-body"><b>Large worlds</b><span class="h-one">Streaming, far stand-ins and editor tools.</span><span class="h-pts"><span>Streamed ground, plants and rock</span><span>Sculpt, paint and draw rivers</span><span>Quality levels from Low to Ultra</span></span></span></a>
<a class="h-card" href="features/physics/"><span class="h-media"><img src="media/physx-campfire.jpg" alt="A campfire at night" loading="lazy" width="1100" height="619"></span><span class="h-body"><b>PhysX</b><span class="h-one">PhysX 5, Flow and Blast as nodes.</span><span class="h-pts"><span>Fire that spreads</span><span>Smoke, fluids and cloth</span><span>Breakable rock and props</span></span></span></a>
</div>

## Compared with Godot 4

<p class="h-sub">What Berlenga adds to a stock Godot 4.8 editor without addons.</p>

<div class="h-table"><table>
<thead><tr><th scope="col">Area</th><th scope="col">Godot 4</th><th scope="col">Berlenga</th></tr></thead>
<tbody>
<tr><th scope="row">Rendering</th><td>Forward+, Mobile, Compatibility</td><td>Adds a Vulkan path tracer, per Environment</td></tr>
<tr><th scope="row">Denoising</th><td>None for path tracing</td><td>DLSS Ray Reconstruction on Windows</td></tr>
<tr><th scope="row">Terrain</th><td>Not built in</td><td>Generated terrain with erosion, rivers, coasts and editor tools</td></tr>
<tr><th scope="row">Trees and plants</th><td>Placed by hand or MultiMesh</td><td>Generated species, placed by climate and terrain</td></tr>
<tr><th scope="row">Sky and weather</th><td>Procedural and physical sky</td><td>Clouds, rain, snow, wind and seasons from one weather map</td></tr>
<tr><th scope="row">Water</th><td>Not built in</td><td>Ocean, shore waves, rivers, lakes and waterfalls</td></tr>
<tr><th scope="row">Physics</th><td>Godot Physics, Jolt</td><td>Adds PhysX 5: cloth, Flow smoke and fire, Blast, fluids</td></tr>
<tr><th scope="row">Large worlds</th><td>Double-precision builds</td><td>Streaming, far stand-ins, terrain as occluder</td></tr>
<tr><th scope="row">Scripting</th><td>GDScript, C#, GDExtension</td><td>GDScript, GDExtension; no C# in release builds</td></tr>
</tbody>
</table></div>

## Start

<div class="h-start">
<a href="getting-started/"><b>Getting started</b><span>Download, open a project, turn on path tracing.</span></a>
<a href="settings/"><b>All settings</b><span>Every setting with its default, searchable.</span></a>
<a href="comparisons/"><b>Comparisons</b><span>Side by side with upstream.</span></a>
</div>
