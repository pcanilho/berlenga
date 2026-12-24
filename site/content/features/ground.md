---
title: "Prints, mud and sand"
weight: 52
group: "Terrain, rock and plants"
summary: "Prints, ruts and tracks in soft ground; vehicles in mud and water; mud, frozen and cracked ground; sand."
---

Ground that takes prints and changes with the weather. The ground material itself is on [Terrain]({{< relref "terrain#ground-material" >}}).

## Prints and soft ground

- **Footprints in ground** (`GroundSurface3D`, `BaseMaterial3D.ground_deform_enabled`): prints in sand, soil, mud and leaf litter; moisture from the weather map, walls slump to the angle of repose, a step on a dry dune slip face sets off a grain flow down it (`slip_avalanches`), and wind fills prints from the upwind side (`wind_fills_prints`). The prints simulate on the GPU (`gpu_simulation`), and fine triangles go only where the ground is marked, wet or rippled (`ground/patch/fine_triangles_where_marked`). Within 8 m of the camera a 1.6 cm field (`near_field`) keeps print rims and lips crisp and matches the ground beyond its edge; boot prints show heel, toe and tread, and wet ground carries on past the deform patch.

  ![Footprints and tracks in dry sand, damp sand, soil, mud and leaf litter, raster and path traced](media/ground-footprints.jpg)

  *Footprints: deepest in mud, shallow in dry sand where the walls slump.*

  ![Boot prints in mud about 1.5 m away, without and with the near field, raster](media/ground-near-field.jpg)

  *Near field: faceted holes become boot soles with a rounded heel, a waist and a toe.*

- **Soft ground** (PhysXVehicle3D `soft_soil`, `parked_settling`; PhysXVehicleWheel3D `tire_pressure`; GroundSurface3D `ploughing`): vehicles sink into soft ground, print ruts and feel its grip and resistance (Bekker-Wong); tyres aired down flatten into a longer contact patch and sink less in sand and mud, but roll harder on firm ground; bodies sliding through sand slow as they plough it; `get_footing_at()` gives walkers effort, speed and slide; old ruts steer the wheels, which slide down a rut wall into it and shove the wall when steering out; wheels sliding sideways across a slope dig in; lugs and chains cut clods out of stiff clay and fling them, or drop them behind the wheel when slow; a vehicle left standing in wet mud keeps settling, and suction holds its tyres as it pulls away.
- **Deep mud** (`GroundSurface3D.mud_layer`, `mud_map`, `data_map`): wet ground, painted or wherever water gathers, gets a soft clay layer that flows as a Bingham fluid (O'Brien and Julien), holds ruts when stiff and lets a car sink to its axles as slurry. It lies on a firm base of varying depth that wheels can dig down to for grip (`subsoil`), and logs and branches settled in it become corduroy that spreads wheel load and snaps when too thin (`mats`). Liquid mud a wheel shoves aside runs on as a wave and the rut closes behind it (`mud_waves`).
- **Scans in prints and ruts** (`TerrainMaterial3D.mud_scan`; sand and beach scans): ruts, berms, digs, wallows and old mud carry the mud scan, raster and path traced, its relief fading where tyres smear the mud glossy, in streaks along the rut where they slipped, or water stands; ruts cut past the topsoil show a lighter, warmer subsoil on their walls; shallow water fills the mud's own hollows first, leaving soaked, glossy crests round each puddle, and crests and rut lips dry duller than the floors and hollows, on the terrain material's deforming ground too. Prints and ruts in sand carry the sand or beach scan, by the terrain's own beach band. On sand, puddles fill the ripple troughs and the grain's hollows first, with a wet ring at the edge, and damp sand dries unevenly, ripple crests and print lips paling while floors and troughs stay dark.
- **Peat bogs** (`GroundSurface3D.peat_bogs`, `peat_water`): a root mat over soft peat bears light vehicles and tears under heavy ones, which drop in; torn ruts fill with dark peat water up to the bog's water table.
- **Hidden and loose stones** (`GroundSurface3D.buried_obstacles`, `buried_density`, `buried_kick`, `stream_stones`): stones and roots hidden in mud lift a sinking wheel and show as ruts deepen, and liquid mud flows round them. Tyres press the mud out round a stone, knock an uncovered one loose, push a stone low in the rut into its floor or squeeze it out under the shoulder, and shove loose stones ahead with a furrow and a heap. Loose stones settle as deep as the mud bears them and become hidden again once out of sight; slurry and debris flows carry them along, and streams roll them on once the current beats their weight, dropping them in slack water, with stones sunk in mud holding harder. The current scours a hole round a stone on a stream bed and leaves a tail of sediment behind it, and stones rolled over a muddy bed stir up silt that drifts downstream.
## Vehicles

- **Tyre clogging** (`PhysXVehicle3D.tyre_clogging`): sticky clay packs the tread until it grips like a slick and balls up on the tyre, shedding in chunks; a lopsided tyre shakes the vehicle until spinning throws it clean, and clay building up inside the arches rubs the tyre once it closes the gap (`arch_clearance`).
- **Treads and chains** (`PhysXVehicleWheel3D.tread`): road, all-terrain, mud or chains per wheel; mud tyres and chains bite deeper and clog less in sticky clay, and each prints its own pattern in the rut.
- **Belly drag** (`PhysXVehicle3D.belly_drag`): a car sunk past its clearance rides on its belly, is dragged by the soil and can high-centre.
- **Winch** (`PhysXWinch3D`: `rated_pull`, `line_speed`, `brake_hold`): a cable winch that slows under load, stalls at its rated pull and slips its brake; the cable sags and lies on the ground.
- **Worn tracks** (`GroundSurface3D.worn_tracks`, `wear_regrowth_days`): repeated wheel passes pack the soil firmer so it sheds rain, flatten the grass and then wear it bare, and it all regrows over weeks; wheels and wallowing animals knead wet clay into a seal, so rain stands in ruts and wallows for days.
- **Stream fords** (`GroundSurface3D.stream_fords`): wheels crossing a stream scour its bed and its soft banks give way under them.
- **Vehicles in water** (`PhysXVehicle3D.river_forces`, `hull_seal`, `hull_leak_area`, `air_intake_height`, `snorkel`; GroundSurface3D `wake_wash`): rivers, fords and floods buoy a vehicle by how much of its body keeps water out and push it with the current, carrying it off when the water is deep and fast; a wading vehicle pushes a bow wave and wake that grow with speed and break on the banks, wetting the strip they run up and slowly wearing it away; at a steady pace the trough behind the bow keeps the water low at the air intake, but too fast the bow wave climbs over it; its cab floods through door and floor gaps until it settles and sinks, then drains on land, and the engine stalls once water reaches the air intake, which a snorkel lifts over the roof.
- **Mud on vehicles** (`PhysXVehicle3D.body_mud`; GroundSurface3D `mud_color`, `mud_color_map`): tyres, arches and bellies cake with the clay they drive through, in the ground's own clay colour, wet at first; it dries with the weather, cracks into curling plates, shakes off on rough tracks and blows off at speed.
## Mud

- **Mud spray** (`PhysXGroundGrains3D.mud_spray`): spinning wheels fling clods of wet clay that land back in the ground.
- **Mud splats** (`PhysXVehicle3D.add_mud_splat()`): clods that hit a vehicle stick as domed splats that drip, dry and wash off in water.
- **Mud on plants** (`GroundSurface3D.plant_mud`): thrown clay and muddy splashes spatter grass and plants, and rain washes it off.
- **Muddy water** (`GroundSurface3D.muddy_water`): tyres and boots churn clay into standing water, which turns milky brown, drifts with the flow and settles out over minutes; tyre spray flies brown and stains the wheel arches.
- **Tracked mud** (`GroundSurface3D.tracked_mud`): tyres, boots and other bodies leaving clay lay a film of mud on firm ground, printed with the tyre's chevron lugs or the boot's heel and forefoot, that fades as they clean and dries pale in place, then lifts as dust under tyres and in the wind, also after a reload, until the trail fades in patches; thrown clods land as cakes of wet clay that dry where they lie.
- **Ruts that stay** (`GroundSurface3D.keep_ruts`, `ruts_time_scale`, `ruts_away_rain`, `ruts_regrowth_time`): prints, ruts, worn tracks, puddles, flood silt, debris fans and loose stones (where they lie, how deep and how turned) are saved per tile as the ground streams out and are still there on return, in the same session or the next, aged by the time away: mud dries, rain softens ruts and puddles evaporate; grass grows back over them with the growing season, stalling in winter and drought; kept puddles keep the clay in their water and the cracks a dried pool left. Water, liquid mud and kept tracks take video memory only once there are any, in snow too.
- **Flood silt** (`GroundSurface3D.flood_silt`): rivers over their banks and other floodwater soak the ground and leave their silt behind as fresh mud: a thin skin, slick while wet, that dries pale and cracks, and once its crust is broken gives dust under tyres and in the wind.
- **Mud slides** (`GroundSurface3D.mud_slides`): soaked mud runs off slopes it can no longer hold and fills the ruts below.
- **Mud on legs** (`GroundLegMud3D`, `boot_suction`): each leg is coated to the depth its foot sank and flecked by the stride; the mud dries over minutes and rinses off in standing water; sticky mud grips a lifting foot, slows the stride and can keep the boot.
- **Standing water** (`GroundSurface3D.standing_water`, `world_puddles`, `add_puddle()`): rain the ground cannot take and ground water gather level in ruts and prints, then soak in and dry, as real geometry in raster and path tracing; puddles form in hollows and wet flats and stay as dry hollows in dry weather; `add_puddle()` digs and fills an irregular clay puddle that stays level on slopes; below 0 C puddles freeze (`puddle_ice`), bearing a foot and breaking into plates under a wheel.
## Frozen and cracked ground

- **Frozen ground** (`GroundSurface3D.frozen_ground`, `needle_ice`, `frozen_crusts`): soil freezes from the top, holds ruts rigid and stands water; frozen bogs and mud bear loads by the frozen layer's thickness and break through under heavy or long-parked vehicles; after the thaw it stays soft for days. Frosty nights lift wet bare soil on ice needles, and the thaw leaves loose crumbs that print deep; needle ice and puddle ice follow the ground's own surface temperature, so clear calm nights just above freezing still grow them.
- **Desiccation cracks** (`GroundSurface3D.desiccation_cracks`, `mud_crusts`): soaked clay dries to a pale matte crust that cracks into plates; light vehicles ride the crust and heavy ones break through to the soft mud below; rain closes the cracks, and each wet-dry cycle makes the pattern more regular.
## Sand

- **Thrown sand** (`PhysXGroundGrains3D`: `tread_depth`, `kick()`): spinning wheels and kicks throw sand that flies and lands back in the ground as fans, with the volume kept; a drifting car throws sand out of the turn, heaps a berm on the outside and scuffs a wide track, and the sand pushes back on the sliding tyre.
- **Wind ripples** (`GroundSurface3D.wind_ripples`; `ripple_extent`): the wind grows ripples about 11 cm apart on dry sand, as geometry in raster and path tracing near the camera and as surface detail beyond it that varies in warp and height with no repeating tile, fading in and out over fields some 16 m across with smooth sand between; heavy minerals gather as dark lines in the troughs under paler coarse crests (`ripple_sorting`); on dry interdune flats, long low granule ripples with coarse crests run across the dune-building wind (TerrainMaterial3D `sand_granule_ripples`, GroundSurface3D `granule_ripples`); past that, the ripples carry on as shading over all sand terrain, leaving steep slip faces bare (`far_ripples`); prints wipe them and they form again, and passing dust devils (`PhysXDustDevils3D`) sweep a band clean that blowing sand fills in again; the calm lee behind obstacles stays smooth (`lee_calm_ripples`), blown sand settles in a tapering tail downwind of shrubs and grass tufts (`plant_wake`), and pebbles and gravel stop sand blowing and rippling (`coarse_armour`). The steps run on a worker thread (`ground/ripples/step_mode`).

  ![Long low granule ripples across dry sand between dune crests, raster](media/sand-granule-ripples.jpg)

  *Granule ripples: long low ripples with coarse crests across a dry interdune flat.*

- **Blowing sand** (`GroundStreamers3D`; `GroundSurface3D.obstacle_lee`): grains hop over dry sand as densely as the wind carries it, in streamers near the threshold wind, and drop in the lee of boulders, walls and parked vehicles.
- **Dust** (`GroundDust3D`, `GroundSurface3D.dust_emission`): the wind lifts dust off dry sand, and sliding tyres lift billowing clouds of it, carried on the wind until it settles; needs volumetric fog.
- **Sand glints** (`GroundSurface3D.sand_glints`): up close, dry sand shows the colours of its grains and the odd grain flashing in the sun; in low sun, sun-aligned grain facets glitter across dry sand.

  ![Dry sand 40 cm from the camera at full resolution, without and with sand glints, raster](media/sand-glints.jpg)

  *Sand glints: the blurred sand surface resolves into single grains up close.*

- **Rain pits** (`GroundSurface3D.rain_pits`): raindrops pit dry sand with small rimmed craters, a new pattern each shower, and the wetted skin dries into a crust that holds off the wind.

  ![Dry rippled sand up close before and after a light shower, raster](media/sand-rain-pits.jpg)

  *Rain pits: a light shower leaves dry sand dotted with small rimmed craters.*

- **Adhesion warts** (`GroundSurface3D.adhesion_warts`): blown dry sand sticks to damp sand at water edges and builds small rough lumps with pale dry tops; rain flattens them.

  ![Damp sand at a pool margin up close, before and after blown sand builds adhesion warts, raster](media/sand-adhesion-warts.jpg)

  *Adhesion warts: blown sand builds pale-topped lumps on the damp margin.*

- **Wet sand** (`GroundSurface3D.water_coupling`; `water_sources`): water fills the pores of sand below it, wets a margin up to 15 cm above still water (`water_fringe`), topped in a dry climate by a pale, patchy salt crust (`salt_crusts`), and drains after, darkening and glossing it, drying back up the beach; damp sand holds steep walls; water faster than the Shields threshold rounds off prints as bed load, keeping the sand volume.

  ![A beach at the swash line with a row of footprints, before and after wet sand, raster](media/sand-wet.jpg)

  *Wet sand: the band the sea has soaked turns glossy and catches the sun.*

  ![Footprints running from dry sand into the wet band at the waterline, raster](media/sand-shore.jpg)

  *Wet sand: dry prints keep sharp walls, the drained band holds a sheen, and prints at the waterline wash out to shallow dips.*

- **Swash marks** (`GroundSurface3D.swash_marks`): each wave leaves a thin scalloped ridge of sand at its highest reach, and higher waves smooth older lines.
- **Runoff channels** (`GroundSurface3D.runoff_channels`): water seeping out of a beach after the tide, and rain the ground cannot take, cuts a braided net of rills from the top of the seepage face and lays the sand down at their foot on a low-tide terrace; on soil it cuts gullies along ruts and spreads a fan below, faster on softer ground.

## Street marks

- **Street decals** (`GroundDecalScatter3D`, `GroundDecalSet`): oil drips, cracks, kerb grime, patches, gum and drain covers placed where traffic and runoff leave them.
- **Worn roads** (`RoadRelief3D`: `traffic`, `roughness_class`, `background_build`): a street surface with crown, gutters, wheel ruts, sags and roughness as geometry, so tyres, water, raster and path tracing meet the same bed; it can build on a worker thread while the game runs.
- **Street water** (`StreetWater3D`: `follow_path`, `soak_rate`, `shift_frame()`): rain runs off the road into ruts, hollows and gutters and stands as puddles; tyres and feet throw it aside and leave wakes, and damp marks stay where it dried.
