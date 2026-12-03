---
title: "Level design"
weight: 102
group: "Large worlds"
summary: "How the world systems are set up in the editor: nodes, curves, brush nodes and painted maps."
---

Each world system is a node set up in the inspector; systems find each other through node paths and the world contracts.

## Editor tools

- **Editor preview** (`generate_on_ready`, `water_on_ready`, `auto_rebuild`, `editor_preview`, `Landscape3D.quick_look`, `TerrainGenerator3D.cache_stages`): ground, water, material, data maps, plants, grass and stones appear in the editor as in the game; nothing generated is saved. On large worlds rough ground shows at once and fills in, nearest first, and the slowest stages are cached, so reopening a level or setting a property back skips them. Sculpt, paint and keep-out edits update the generated world as you make them, plant fields showing a thinned preview while you drag; long steps show a progress dialog with their stage, and ground still loading shows in the status bar.

  ![The editor with a generated world, three paint strokes on a sculpt layer raising a ridge, the painted height shown in orange](media/editor-sculpt.gif)

  *Sculpting a generated world in the editor: each stroke on the sculpt layer raises the ridge as it is painted.*

- **Mask painting** (Paint Mask in the 3D toolbar): paint any `*_map` or `*_mask` slot on the ground with Add, Subtract, Replace and Smooth; each stroke is one undo step. Ctrl reverses, Shift smooths, Alt+click picks the value, [ and ] resize, Esc or right-click cancels.
- **Point Sun** (Point Sun in the 3D toolbar, with a sun or `WeatherMap3D` selected): drag in the view to aim the sun at the cursor; the toolbar shows its heading and elevation. Shift puts it behind the thickest cloud nearby, right-click cancels; each drag is one undo step.
- **Place Setup** (Place Setup in the 3D toolbar, with a plant field selected): gives the field a ready-made setup, such as the bamboo meadow, with its species, surveyed mix and the shared systems' settings; click the ground to drop it inside an outline, Esc or right-click cancels, one undo puts it back. Grove anchor discs show on the ground with handles to move and size them. The setups are on [Vegetation]({{< relref "vegetation#ready-made-setups" >}}).
- **World Map** (bottom panel): the whole world from above with relief, rivers, water, geology, sediment, biome maps and the map being painted as layers; wheel zooms, middle-drag pans, double-click moves the 3D view there, and with Paint Mask on, strokes on the map paint and undo as in 3D.
- **Shot list** (`ShotList`): named camera shots on an `AnimationPlayer`, added from the editor view (Add Shot, Add Key) and rendered by name with Movie Maker, raster or as a raster and path-traced pair.
- **Species mix** (`Biome.mix`): the field's inspector shows each species' surveyed frequency as a slider beside how often it was placed, with its source; each drag is one undo step. The mix itself is on [Vegetation]({{< relref "vegetation#survey-species-mix" >}}).
- **Outline fill** (`WorldFill3D`): grows its chosen field only inside its outline and keeps other plants out.
- **Keep-out areas** (`WorldExclusion3D`): a closed curve, open track or box keeps plants, grass or stones out, with a soft edge.
- **Hand-placed plants** (`PlacedPlant3D`): one plant of a species, with its footprint kept clear of procedural plants and stones.
- **Biome map** (`biome_map`, `biome_channel`): fields share one painted map, a channel each; overlapping paint splits the ground.
- **Sculpt layers** (`TerrainSculptLayer3D`): painted height offsets over the generated ground; lakes and rivers settle round them, and turning a layer off restores the ground.

## Terrain

- **Generate** (`TerrainGenerator3D`: `generate_on_ready`, Generate button): generates the ground when the scene opens and writes it into the ground node on Generate.
- **Drawn rivers** (`TerrainRiver3D` under the generator): a drawn curve cuts a channel that only falls, with step pools and plunge pools on steep runs, and lays a river along it.
- **Ranges and guides** (`ranges`, `TerrainGuide3D`: Raise, Lower, Bar, Coast, Beach): curves drawn with the Path3D editor shape the relief before erosion.
- **Touch-ups** (`TerrainBrush3D` under the generator, `touch_up_changed`): brush nodes moved with the gizmo raise, lower or flatten ground; brush and sculpt strokes update only the ground they reach, and lakes and rivers re-solve around them.
- **Painted maps** (`uplift_map`, `sea_map`): images over the generator's rectangle steer uplift and sea.
- **Ground material** (`TerrainMaterial3D`): rock, scree, soil, alluvium and sand follow the generator's geology; no splat painting.
- **Data maps** (`TerrainDataMap3D`): slope, curvature, wetness and water distance, baked once for placement rules.

## Plants, rocks and ground

- **Placement rules** (`PlantSpecies`: `slope_range`, `height_range`, `wetness_range` and others): each species is kept where its rules allow.
- **Density masks** (`VegetationField3D.density_mask`, `PlantSpecies.mask_channel`): a painted image thins or clears species by channel.
- **Rocks** (`RockField3D`): scree, river cobbles, shore stones, erratics and cliff blocks placed from the terrain.
- **Ground type** (`GroundSurface3D`: `type_map`, `mud_map`): sand, soil and mud follow painted maps and the weather.

## Weather and snow

- **Weather** (`WeatherMap3D`: `painted_map`): painted cloud and rain over a region; the rest follows the base settings.
- **Snow** (`SnowCover3D`, `SnowSurface3D`): the snowpack builds from the weather and the terrain.
