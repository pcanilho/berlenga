---
title: "Berlenga"
description: "A game engine built on Godot, with Vulkan path tracing and DLSS Ray Reconstruction. Procedural terrain, vegetation and rock, with editor tools for huge worlds, plus a simulated world where weather, water, fire, snow and ground act on each other, with PhysX physics."
---

<div class="h-stage">
<section class="h-hero">
<div>
<h1><span>Berlenga</span></h1>
<p class="h-lead">A game engine with path tracing, procedural natural worlds and a linked weather simulation.</p>
<p class="h-base">Built on Godot 4.8-dev. Your projects, GDScript and addons open as they are.</p>
{{< release-line >}}
</div>
<div class="h-btns"><a class="btn primary" href="getting-started/#download" data-dl-hero>Download</a><a class="btn" href="getting-started/">Getting started</a><a class="btn src" href="https://github.com/pcanilho/berlenga">Source</a></div>
</section>
<figure class="h-reel h-fade" data-fade>
<div class="h-frame">
<div class="h-shot on" data-cap="Bamboo and grass in a gusting wind under a storm sky. Path traced, for desktops." data-area="Vegetation" data-href="features/vegetation/#ready-made-setups">{{< pic "media/home-bamboo.jpg" "Bamboo stems and meadow grass bending in the wind against a stormy evening sky" "(max-width: 860px) 140vh, 100vw" "eager" >}}</div>
<div class="h-shot" data-ms="15100" data-cap="Made for phones: a ship's lap past breaking stone, tearing cloth, strand hair, smoke, fire and surf. Mobile renderer, captured on a computer." data-area="Mobile" data-href="mobile/#physics"><video muted loop playsinline preload="metadata" poster="media/ship-harbour.jpg" aria-label="A ship sails round a small harbour, through a boom of buoys and coloured smoke, brings down a stone tower and tears three sheets with its mast"><source src="media/ship-harbour.mp4" type="video/mp4"></video></div>
<div class="h-shot" data-cap="A generated valley in a world 4 by 5 km, under a moving sky. Raster." data-area="Terrain, rock and plants" data-href="terrain-rock-and-plants/"><video muted loop playsinline preload="metadata" poster="media/home-loop.jpg" aria-label="A mountain range above a valley of grassland and trees, with clouds drifting over it"><source src="media/home-loop.mp4" type="video/mp4"></video></div>
<div class="h-shot" data-cap="Surf over sand ripples. Raw renderer output, no denoiser." data-area="Weather and water" data-href="weather-and-water/">{{< pic "media/shore-surf.jpg" "Breaking waves open into torn lace foam over sand ripples in the shallows" "(max-width: 860px) 140vh, 100vw" >}}</div>
<div class="h-shot" data-cap="A generated coast: ridge, plain, river and sea in one world. Raster." data-area="Large worlds" data-href="large-worlds/">{{< pic "media/large-worlds-coast.jpg" "A coastal plain with trees and a river below a mountain ridge, the sea running to the horizon" "(max-width: 860px) 140vh, 100vw" >}}</div>
<div class="h-shot" data-cap="Cumulus over grassland, shaped by the weather map." data-area="Weather and water" data-href="weather-and-water/">{{< pic "media/sky-clouds.jpg" "Cumulus over grassland and mountains" "(max-width: 860px) 140vh, 100vw" >}}</div>
</div>
<figcaption>Bamboo and grass in a gusting wind under a storm sky. Path traced, for desktops. <a href="features/vegetation/#ready-made-setups">Vegetation &rarr;</a></figcaption>
</figure>
</div>

<dl class="h-facts">
<div><dt>Built on</dt><dd>Godot 4.8-dev and <a href="https://github.com/NVIDIA-RTX/godot">NVIDIA-RTX/godot</a></dd></div>
<div><dt>Scripting</dt><dd>GDScript, C++ and Rust</dd></div>
<div><dt>Platforms</dt><dd>Windows and Linux; macOS raster only; games export to Android and iOS</dd></div>
<div><dt>License</dt><dd><a href="license/">MPL 2.0 and MIT</a></dd></div>
</dl>

## Features

<p class="h-sub">Each feature is off or absent until you use it. A project without Berlenga nodes renders as in Godot.</p>

<div class="h-grid">
<a class="h-card wide" href="path-tracing/"><span class="h-media">{{< pic "media/home-lights.jpg" "A grid of street lamps, every one lit" "(max-width: 860px) 100vw, 540px" >}}</span><span class="h-body"><b>Path tracing</b><span class="h-one">Vulkan path tracer with DLSS Ray Reconstruction.</span><span class="h-pts"><span>Thousands of lights</span><span>Emissive surfaces light the scene</span><span>Refraction through glass, water and ice</span></span></span></a>
<a class="h-card wide" href="terrain-rock-and-plants/"><span class="h-media">{{< pic "media/home-coast.jpg" "A bay below a mountain range" "(max-width: 860px) 100vw, 540px" >}}</span><span class="h-body"><b>Terrain, rock and plants</b><span class="h-one">Generated from geology, climate and plant data.</span><span class="h-pts"><span>Eroded terrain, rivers and coasts</span><span>Sixty-two tree species and over a hundred plants</span><span>Rock types with their own joints and weathering</span></span></span></a>
<a class="h-card" href="weather-and-water/"><span class="h-media">{{< pic "media/sand-shore.jpg" "Footprints in wet sand at the waterline" "(max-width: 860px) 100vw, 540px" >}}</span><span class="h-body"><b>Weather and water</b><span class="h-one">One weather map read by every system.</span><span class="h-pts"><span>Rain, snow, wind and seasons</span><span>Ground keeps prints and ruts</span><span>Ocean, rivers and lakes</span></span></span></a>
<a class="h-card" href="large-worlds/"><span class="h-media">{{< pic "media/large-worlds-coast.jpg" "A coastal plain with trees and a river below a mountain ridge" "(max-width: 860px) 100vw, 540px" >}}</span><span class="h-body"><b>Large worlds</b><span class="h-one">Streaming, far stand-ins and editor tools.</span><span class="h-pts"><span>Streamed ground, plants and rock</span><span>Sculpt, paint and draw rivers</span><span>Quality levels from Low to Ultra</span></span></span></a>
<a class="h-card" href="physx/"><span class="h-media">{{< pic "media/physx-campfire.jpg" "A campfire at night" "(max-width: 860px) 100vw, 540px" >}}</span><span class="h-body"><b>PhysX</b><span class="h-one">PhysX 5, Flow and Blast as nodes.</span><span class="h-pts"><span>Fire that spreads</span><span>Smoke, fluids and cloth</span><span>Breakable rock and props</span></span></span></a>
</div>

## Technology

<p class="h-sub">How the main systems work, with the papers they follow.</p>

{{< tech-cards >}}

## Compared with Godot

<p class="h-sub">What Berlenga adds to a stock Godot 4.8 editor without addons.</p>

<div class="h-table"><table>
<thead><tr><th scope="col">Area</th><th scope="col">Godot</th><th scope="col">Berlenga</th></tr></thead>
<tbody>
<tr><th scope="row">Rendering</th><td data-l="Godot">Forward+, Mobile, Compatibility</td><td data-l="Berlenga">Adds a Vulkan path tracer, per Environment</td></tr>
<tr><th scope="row">Denoising</th><td data-l="Godot">None for path tracing</td><td data-l="Berlenga">DLSS Ray Reconstruction on Windows</td></tr>
<tr><th scope="row">Terrain</th><td data-l="Godot">Not built in</td><td data-l="Berlenga">Generated terrain with erosion, rivers, coasts and editor tools</td></tr>
<tr><th scope="row">Trees and plants</th><td data-l="Godot">Placed by hand or MultiMesh</td><td data-l="Berlenga">Generated species, placed by climate and terrain</td></tr>
<tr><th scope="row">Sky and weather</th><td data-l="Godot">Procedural and physical sky</td><td data-l="Berlenga">Clouds, rain, snow, wind and seasons from one weather map</td></tr>
<tr><th scope="row">Water</th><td data-l="Godot">Not built in</td><td data-l="Berlenga">Ocean, shore waves, rivers, lakes and waterfalls</td></tr>
<tr><th scope="row">Physics</th><td data-l="Godot">Godot Physics, Jolt</td><td data-l="Berlenga">Adds PhysX 5: cloth, Flow smoke and fire, Blast, fluids</td></tr>
<tr><th scope="row">Large worlds</th><td data-l="Godot">Double-precision builds</td><td data-l="Berlenga">Streaming, far stand-ins, terrain as occluder</td></tr>
<tr><th scope="row">Scripting</th><td data-l="Godot">GDScript, C#, GDExtension</td><td data-l="Berlenga">GDScript, GDExtension; no C# in release builds</td></tr>
</tbody>
</table></div>

## Start

<div class="h-start">
<a href="getting-started/"><b>Getting started</b><span>Download, open a project, turn on path tracing.</span></a>
<a href="settings/"><b>All settings</b><span>Every setting with its default, searchable.</span></a>
<a href="comparisons/"><b>Comparisons</b><span>Side by side with upstream.</span></a>
</div>
