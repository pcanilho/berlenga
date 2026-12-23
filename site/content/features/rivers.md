---
title: "Rivers and currents"
weight: 85
group: "Weather and water"
summary: "Rivers, currents, white water, waterfalls, floods and live water that fills and drains."
---

Moving water on land. Sea, lakes, shore and light in water are on [Water]({{< relref "water" >}}).

## Currents and rivers

- **Currents** (`current`, `flow_period`): flow round rocks and along shores carries waves, foam and floating objects.

  ![Floating boxes drift on a current past a rock](media/currents.gif)

  *Currents: the boxes drift past the rock.*

- **Live flow** (`live_flow`, `wall_friction`): near the player, rocks and banks shed wakes and eddies. Splashes and wakes near the camera wash up beaches and banks and drain back.

  ![Flecks carried past a rock, baked flow vs live flow](media/live-flow.gif)

  *Live flow: the streaks roll up into a wake behind the rock.*

  ![A river with live flow: a rock sheds a swinging wake and a floating box swirls in it](media/river-live.gif)

  *River live flow: the wake swings behind the rock.*

- **Live water** (`PhysXLiveWater3D`, `streaming`): water from springs, rain or a breaking dam runs downhill over any ground, fills hollows and floods. The live area follows the camera; water left behind stays in place and flows again on return.
- **Buoyancy from shapes** (PhysXBuoyancy3D `volume_mode`, `mass_from_densities`): bodies take their volume from their collision shapes and their mass from per-shape densities, so wood, ice and steel hulls float at their real drafts.
- **Bodies push water** (`PhysXWaterPusher3D`): legs, hulls and props push live water, seas and rivers aside as they move, heaping water ahead and leaving a wake behind.
- **White water** (`flow_foam`): foam in fast water, trailing rocks and drifting downstream.

  ![Foam lines trailing a rock in a current](media/white-water.gif)

  *White water: foam peels off both sides of the rock.*

- **Rivers** (`PhysXRiver3D`: `discharge`, `roughness`, `max_slope`): drawn as a curve; finds its depth and never runs uphill.

  ![A river with a cascade, raster vs path traced](media/river.jpg)

  *Rivers: the cascade and the white water below it.*

  - Pools behind bumps, draws down before steps and ends fast reaches in a hydraulic jump; the surface banks up round bends (`gradually_varied_flow`, `bend_superelevation`).
  - A train of smooth standing waves below a weak hydraulic jump, and cross-waves where fast water narrows (`standing_waves`).
  - A river leaving a lake carries what the lake passes over its sill, drowned or free, and the lake settles at the level where its outlets pass its inflow (`source_lake`, `level_from_flows`).
  - Cascades into white water; `carve` emits channel brushes for a terrain deformer.
  - River surface (`foam_crisp`, `ripple_detail`, `caustics_strength`): crisp foam that drains into lace, capillary ripples, and sun caustics on the bed from the river's own ripples.
  - Sediment (`add_sediment()`, `add_sediment_mass()` on rivers and lakes): rivers carry silt and ash downstream and lakes settle it out, and debris flows dump their fines in at once, up to hyperconcentrated flow; silt turns the water tan to brown, after measured silt optics, and ash greys it; waterfalls on silty rivers fall as a tan curtain and their white water turns beige, raster and path traced alike. Silt entering by one bank runs down that bank as a plume and spreads across over tens of widths, and slack water by the banks and in pools silts up.
  - Live ripples (`live_surface_waves`, `live_near_mesh_spacing`): ripples travel at their own speed, wrap round stones and reflect off the banks, and near the camera they are real geometry.
  - Rocks part the current and trail foam (`obstacle_collision_mask`); near the camera they shed eddies and a swinging wake (`live_flow`).

    ![A river parting round a rock, raster vs path traced](media/river-rocks.jpg)

    *Rivers round rocks: foam trails behind the rock.*

  - Joins lakes, the sea and other rivers (`mouth_target`), ponding to the water level; tributaries add their flow.

    ![Two rivers join and flow into a lake, raster vs path traced](media/river-joins.jpg)

    *River joins: two streams merge and spread into the lake.*

  - Waterfalls (`fall_min_height`): a falling sheet that thins, whitens and breaks up, with a boiling pool and spray.

    ![A waterfall from a river lip into a pool, raster vs path traced](media/waterfall.jpg)

    *Waterfall: the sheet breaks up into white water above the pool.*

  - Waterfall mist (`fall_mist_amount`, `PhysXWaterMist3D`): a simulated mist grid per fall, drawn as a raster FogVolume and path traced; the mist wets the rock and ground it drifts over (`wet_surfaces`).

    ![A waterfall into a pool, raster, before and with mist](media/waterfall-mist.jpg)

    *Waterfall mist: a haze now rises from the pool and drifts past the fall.*

  - Waterfall sound (`PhysXRiver3D.fall_sound`): each fall roars at its foot, synthesised from the ringing of the bubbles its plunge entrains, pitched by impact speed and levelled by its power; nothing is recorded.

  - Living waterline (`edge_lap_height`, `edge_relief`, `edge_foam`): edges lap with the flow, look ragged and carry a thin foam band.
- **Contact waterfalls** (`PhysXWaterfalls3D`, `contact_falls`, `wet_margin`, `surface`): water that clings to steep rock, as wide as its flow, clear at the lip and white below the inception point, with soft wandering edges, wet rock beside it and spray off ledges. Thin falls over stepped rock run ledge to ledge as threads with wet rock between them, as their flow sets (`rock_step`); big flows stay fully covered. The sheets follow cliff relief ledge by ledge. Falling water counts as water for everything it touches: bodies and clothes in a fall get wet and are pushed down.

  ![A contact waterfall running down a rock face, raster](media/contact-falls.jpg)

  *Contact waterfall: white water down the face, thinning at its soft edges, with darker wet rock beside it.*

- **Plunging waterfalls** (`plunge_falls`, `column_density`, `wind_exposure`): tall falls break up into a falling column of clumps slowed by the air, inside a spray veil and soft mist; where the face leans into the jet, the fall keeps to the rock and fans out down it.

- **Faster flow bakes** (`physics/physx_3d/water/multigrid_flow`): multigrid-preconditioned conjugate gradients bake the flow 7 to 10 times faster than SOR.
