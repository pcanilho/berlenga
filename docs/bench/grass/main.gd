extends Node3D
# GrassField3D: blades around the camera on gentle hills with a pond (no grass under water),
# wind bending them, density thinning with distance.
#
# godot --path docs/bench/grass --rendering-driver vulkan -- [options]
#   --test           checks, print PASS/FAIL, quit
#   --raster         raster only (default path traced)
#   --no-instance-state  rendering/gpu_driven/instance_state off: each vertex() works its plant wind out itself (A/B)
#   --no-mm-cull     rendering/gpu_driven/multimesh_culling off: MultiMeshes draw every instance in every view (A/B)
#   --no-occlusion   rendering/gpu_driven/occlusion_culling off: the motion pass culls MultiMeshes by view only (A/B)
#   --no-mm-lod      rendering/gpu_driven/multimesh_lod off: every MultiMesh instance at the LOD of its nearest point (A/B)
#   --no-mm-ranges   rendering/gpu_driven/multimesh_visibility_range off: near/far cells swap whole, alpha-faded (A/B)
#   --no-clusters    rendering/gpu_driven/cluster_culling off: big meshes drawn whole, not by surviving clusters (A/B)
#   --no-color-occlusion  rendering/gpu_driven/color_pass_occlusion off: the colour pass draws all the prepass drew (A/B)
#   --no-prepass-occlusion  rendering/gpu_driven/prepass_occlusion off: the prepass draws every GPU-culled record in one phase (A/B)
#   --no-visible-record-filter  rendering/gpu_driven/visible_record_filter off: colour and motion passes draw every culled record the prepass drew, seen or not (A/B)
#   --no-color-motion  rendering/gpu_driven/color_pass_motion_vectors off: the depth prepass writes the motion vectors of moving plants, for every record it draws (A/B)
#   --no-shadow-receiver-mask  rendering/gpu_driven/shadow_receiver_mask off: shadow cascades draw every GPU-culled record their frustum holds (A/B)
#   --no-motion-previous-vertex  rendering/gpu_driven/motion_previous_vertex off: the motion pass runs vertex() twice (A/B)
#   --no-cluster-lod rendering/gpu_driven/cluster_lod off: big meshes by their discrete LODs, whole (A/B)
#   --no-shadow-lods  GrassField3D.shadow_lods off: every sun cascade draws the full blades (A/B)
#   --no-blade-state  GrassField3D.blade_state off: each blade vertex works out its wind again (A/B)
#   --no-ray-shells  GrassField3D.ray_shells off: no path tracing sward shells for the blade tiles (A/B with ray_proxies)
#   --blade-wind-state  GrassField3D.blade_pose_state off: only the wind per blade, the pose per vertex (A/B)
#   --shots=FILE     several shots of one built scene in one launch: each line of FILE holds one shot's --raster,
#                    --taa, --spp, --frames, --out and any --set=<setting>:<value> (e.g. a raster and a path traced pair,
#                    or realtime A/Bs of per-frame settings); the scene args stay on the command line.
#                    --hide=A,B on a later shot hides the nodes named or of class A, B for that shot (a pass's cost by
#                    what it draws; GRASS_HIDE lists what matched).
#                    tools/split_shot_log.py LOG cuts the launch's log into one log per shot for tools/perf_gate.py
#                    --parts-thin=K on a later shot sets every vegetation mesh's parts thinning (keep K of its part
#                    records per level of detail) for that shot: the parts' share of a pass (GRASS_PARTS_THIN).
#                    --plant-shader=rest|lean|filter (or several) on a later shot redraws the same plants with cheaper shaders, to
#                    tell what a pass waits for (GRASS_PLANT_SHADER): rest = no wind, bend or card reduction (short vertex
#                    work, same outputs), lean = a flat fragment (same vertex work, few outputs left to write),
#                    filter = tree leaves no longer thin casters: every path traced shadow ray runs their shader.
#   --spp=N          path tracing samples (default 16)
#   --pt-debug=N     Environment.pathtracing_debug_mode N (24: timing heatmap, where the trace spends its time)
#   --pt-mesh-lod    rendering/pathtracing/mesh_lod on: the path tracer traces each mesh at the raster's LOD (A/B)
#   --no-ground-bounce-lod  with --terrain-material: TerrainMaterial3D.bounce_lod off, full ground detail at path
#                    traced bounces (A/B of docs/ideas/pt-bounce-cost.md, step 2)
#   --no-rc-before-material  rendering/pathtracing/radiance_cache_before_material off: the radiance cache is read only
#                    after the material (A/B of docs/ideas/pt-bounce-cost.md, step 1)
#   --rc-every-bounce  rendering/pathtracing/radiance_cache_every_bounce on: SHaRC's rules, the cache read at every
#                    bounce and trained deeper (default since 7 Dec; docs/ideas/pt-bounce-cost.md, step 3)
#   --rc-off         rendering/pathtracing/radiance_cache off (the no-cache arm of an A/B)
#   --rc-per-frame   rendering/pathtracing/radiance_cache_per_frame on: ORCA, the cache rebuilt every frame from a
#                    sparse pass (docs/ideas/orca-radiance-cache.md)
#   --tet-cages      rendering/pathtracing/tet_cages on: swaying plants off view or far away follow tetrahedral cages
#   --cage-sync      rendering/pathtracing/tet_cage_async_build off: each cage lands whole in the frame that starts its
#                    build, so launches repeat frame for frame (image gates between launches)
#   --rt-unbudgeted  no per-frame cap on the path tracer's dynamic BLAS builds and refits: every swaying plant updates
#                    every frame (realtime timings are only valid with every plant moving)
#   --raster-time[=N]  before the still, the viewport's GPU time over N live frames (8) as GRASS_RASTER_TIME (raster A/Bs)
#   --realtime[=S]   the shot as a game would run it: 1 spp, DLSS upscaling from S of the output (default 0.5), the sky's
#                    cloud reprojection on; before the still, --time-frames=N (240) live frames are timed and printed
#                    as GRASS_REALTIME (wall ms per frame: mean, median, 95th percentile; worst= the longest frame, which
#                    perf_gate does not gate). --fg[=N] adds DLSS frame generation at Nx (2, 3, 4; 0 = most the GPU
#                    allows), --reflex=M sets Reflex; FG_REPORT gives shown fps and latency
#   --window=exclusive|borderless  window for frame generation A/Bs: exclusive full screen, or a borderless window
#                    exactly the screen's size (no 2 px overhang or clip region, unlike Godot's own full screen)
#   --sr-preset=X --rr-preset=X  DLSS Super Resolution / Ray Reconstruction preset (A/B of the transformer models)
#   --sky-params=name:value,...  the weather sky's shader parameters (cloud_steps, cloud_light_steps, ...): cost A/B
#   --sky-reprojection-half  the sky's reprojection accumulates at half resolution
#   --sky-reprojection-block8  the sky draws one pixel of each 8x8 block a frame, following the cloud layer (the default)
#   --sky-reprojection-block4  one pixel of each 4x4 block a frame (the default before 7 Dec)
#   --sky-reprojection-settled  one 4x4 tile in 16 a frame (each pixel every 256 frames), revealed sky at the 4x4 rate
#   --no-cover-map   the weather sky computes its cover noises per sample instead of reading the baked map
#   --no-sky-view-table  the weather sky marches the whole air per pixel (no sky-view table)
#   --no-cell-mask   the weather sky's cloud search walks every neighbouring cell
#   --no-cell-table  the weather sky draws each cloud cell per sample instead of reading the table baked once a frame (WeatherMap3D.cloud_cell_table, on by default; --cell-table is accepted and changes nothing)
#   --no-sky-vis     the weather sky computes its cloud sky light probes per sample instead of the bake round the camera (WeatherMap3D.cloud_sky_vis, on by default; --sky-vis is accepted and changes nothing)
#   --wind=x,z       fallback wind in m/s (default 3,1); 0,0 for still grass
#   --weather        a WeatherMap3D drives the wind instead
#   --crop=NAME      a field of wheat, barley, oats or rye instead of the meadow (GrassField3D.crop),
#                    400 tillers per m2 in rows 12.5 cm apart (--grass-density sets the tillers)
#   --stage=N        the crop's growth stage, BBCH (default 75: milky ripe; 99 harvested stubble)
#   --crop-close     the crop seen from 1.1 m, 2.5 m off its ears
#   --fields         three fields (GrassField3D.fields) seen from 16 m up: ripe with tramlines every 24 m
#                    and an 8 m headland, one at stem elongation drilled across, one harvested stubble
#                    with the combine's straw swaths; meadow round them, kept out of the fields
#   --fields=stubble the same, from 1.7 m at the stubble's edge, over its swaths
#   --clusters=0|1   animated plants traced from cluster BLASes rebuilt every frame (RTX Mega Geometry; default 1,
#                    where the GPU has them) or from refitted BLASes under the update budget (0)
#   --frames=N       frames before the capture (default 20; path traced, more until no surface waits for its first capture)
#   --grass-density=N  blades per m2 of the tall grass near the camera (default: the field's, 120)
#   --sun-yaw=D      sun heading in degrees (default 150, against the light; -30 lights the view from behind)
#   --sun-elev=D     sun elevation in degrees (default 28)
#   --sun-right=D    with --bamboo-shot: the sun's heading right of the view (default: behind the thickest cloud 22 to
#                    50 degrees right and 12 to 22 up, where the clip's glow is)
#   --ambient=K      the sky light's energy times K
#   --sun-energy=E   the sun's energy (1; a scene's may be brighter)
#   --shadow-max=M   the sun's shadow distance (default 100; a landscape's is thousands of metres)
#   env GRASS_DIAG=noshadow|nosun|nograss|notrample|novf|vf1|nounder|bounce0|ssaa|nossao|fsr2: lighting diagnostics (grass.md, "Light inside the sward")
#   --flower-drifts=0  meadow flowers without their drifts (VegetationField3D.flower_drifts): the before frame
#   --cpu-fill       build grass tiles on the CPU instead of the GPU fill (grass.md, stage 3a)
#   --litter-wind=x,z  downwind lean of the leaf drift (VegetationField3D.litter_wind), e.g. 0.6,0
#   --day=D          the season of day D from a WeatherMap3D: the sward's greenness, flowering,
#                    ferns (docs/ideas/vegetation-seasons.md)
#   --drought        with --day: a dry climate (300 mm a year, falling in winter), for a summer drought; the sward and
#                    plants keep off the climate's bare soil patches (climate_bare; env GRASS_BARE=0: they don't)
#   --frost          with --day: a dry continental climate (January -8 C, July 18 C, little snow), for a hard frost
#   --tundra[=C]     with --day: a cold, wet climate with a July mean of C (default 6) C at the ground: tundra's open, low
#                    cover (WorldContracts::bare_share_for_july; env GRASS_BARE=0: the before frame)
#   --pollen-cloud   a meadow in flower shedding pollen in a dry 10 m/s wind (PollenCloud3D; use --day=165, --frames)
#   --river          river scout: a PhysXRiver3D down a valley with a floodplain; its flood mark
#                    (WorldWater.high_water_at) lays wrack lines and combs the grass. Seen from the bank.
#   --flood=H[,D]    a flood peaked H m over the pond D days ago (default 10): wrack lines along the mark, the grass
#                    under it combed flat and silted (WorldWater.high_water_at through a script stub)
#   --seed-down      with --day (late summer, e.g. 245): thistledown loosed by a 10 m/s dry wind (SeedDown3D),
#                    seen from beside a thistle in seed
#   --thin-snow=D    a uniform fresh snowpack D m deep on the snow globals (thin snow on the sward; no SnowCover3D)
#   --snowy          with --day: a snowy winter (January -6 C, July 18 C, 1100 mm): a long lie, then the sward after
#                    the melt (GrassField3D.snowmelt); prints GRASS_MELT (days lain, days since the melt, matting)
#   --hay=D          the meadow round the camera mown D days ago (GrassField3D.hay_meadows): 0 swaths, 1-2 tedded,
#                    3 windrows, 4 and on stubble growing back; --hay-rain=MM: rained on while it lay (dull, bleached)
#   --out=path.png   save the last frame
#   --clip=dir       save every frame from 20 (or --clip-from=N) on as PNGs (for a GIF); runs
#                    itself with --fixed-fps 30 unless given one (12 aliases leaf flutter, 6-14 Hz)
#                    so each frame steps 1/30 s: a cloud frame takes
#                    about 20 s, and on the real-time clock every frame jumped 20 s of wind and flutter ahead (jitter)
#   --layers=0       only the tall blades (no undercoat, ground tint, view facing, clover, flowers)
#   --close          the closer view used by --trample
#   --ruts           with a GroundSurface3D of wet soil: a pair of tyre ruts in the close view; the blades lie
#                    flat or are torn out where the ground is pressed (docs/ideas/mud.md)
#   --ruts=worn      a worn-in track instead (mud round 14.2): two wheel lines worn by 60 passes near the eye down
#                    to 2 further off, no ruts; the sward lies flat, thins and goes bare with the passes
#   --ruts=mud       the same, with clay thrown onto the sward beside the left rut and muddy water splashed beside
#                    the right one (mud round 7: mud on the blades and plants)
#   --notex          plants without their generated leaf textures
#   --forest         a wood of stand-in trees: forest floor (litter, moss, bilberry, fern) in
#                    their shade, meadow in the open (PlantSpecies.shade_range)
#   --forest=in      the same, standing inside the wood
#   --floor-scans[=DIR]  the scanned forest floor and moss detail (VegetationField3D.load_floor_scans; default
#                    ../landscape/art/terrain_layers; =0 without)
#   --stand=S        the wood's trees and their floor set (PlantGenerator.make_floor): beech, oak,
#                    spruce (montane), pine (heath), larch (subalpine) or mixed (beech and spruce);
#                    the ground's litter follows the crowns. Use with --forest=in.
#   --swamp          wetland zonation round the pond: water lilies afloat, bulrush and reed in the
#                    shallows, soft rush on the wet shore (docs/ideas/plant-generator.md)
#   --swamp=close    the same, looking down on a water lily
#   --turf=0         without the near turf layer
#   --floor=0        without the litter on the ground under the crowns (cost comparison)
#   --sward-shade=0  with --forest: the grass grows through the bracken and bramble stands (before shot)
#   --rocks=N        N boulders (lumpy weathered rocks) 3 to 10 m in front of the camera; the fields keep
#                    out of them (obstacles) unless --rocks-through
#   --storm[=H]      a wet 12 m/s gale from +x for H hours (default 1) before the shot, with the wind still blowing:
#                    the meadow lodged in swirled patches (GrassField3D.lodging, docs/ideas/vegetation.md "Storm lodging")
#   --fairy          looks at the meadow fairy ring nearest the default view (GrassField3D.fairy_rings)
#   --steep          a grazed hillside at about 35 degrees, seen across the slope from 1.7 m: the terracettes' worn
#                    treads along the contours (GrassField3D.terracettes; GRASS_TERRACETTES=0: without)
#   --deer-bed       looks at the freshest deer bed near the default view (GrassField3D.deer_beds), from 3 m off and 1.6 m up
#                    (the bed's day: --day's, else 180; GRASS_DEER_DAY=D another)
#   --bamboo         running bamboo groves in the meadow (PlantGenerator.make_bamboo)
#   --bamboo-shot    with --bamboo: the bamboo meadow test shot (a reference clip): from 0.5 m at a grove's downwind
#                    edge looking out over the meadow, the culms overhead at the left, a storm sky
#                    (WeatherSkyMaterial), low mist (height fog), a dark AgX grade and depth of field; use --weather
#                    --wind=7,0 and a portrait --resolution
#   --fog            flowering Yorkshire fog in drifts through the meadow (PlantGenerator.make_flowering_grasses, by the
#                    season of --day: heads from late May, seed heads into August)
#   --grazed         the tall grass grazed short (5 to 14 cm), as on upland pasture
#   --path[=P]       a worn path winding away from the camera, P passes a year (default 3000, a busy footpath; GrassField3D.paths,
#                    VegetationField3D.paths): the sward and plants thin and shorten towards its line
#   --deer-wood=P    a woodland clearing ringed by TreeGenerator's real trees, from 1.6 m inside it across to the far
#                    edge, under deer browsing pressure P over the clearing and the wood (WorldStand.add_browse): P > 0
#                    the deer wood (STAND_DEER_WOOD: the browse line under the crowns) with make_floor's browse set, the
#                    sward cropped; P = 0 the beech stand unbrowsed (the before shot)
#   --taa            temporal antialiasing on (still shots: give it 20 frames or more)
#   --trails         game trails (VegetationField3D.make_game_trails between five places over the meadow, published on
#                    WorldStand.set_trails): the sward and plants worn along them, from 1.6 m on the busiest stretch
#   --graze=P        a deer browse disc of pressure P (WorldStand.add_browse, 6.5 m) 6 m ahead, framed from 1.6 m: a
#                    grazed lawn edged by the standing sward
#   --burn=A         a burn scar A years old (WorldBurnScar3D, 20 x 12 m) in the view: the sward grows back over
#                    GrassField3D.burn_recovery (2 years), short and sparse first; GRASS_NO_FLUSH=1 without the
#                    regrowth flush (the before frame)
#   GRASS_FIBRE=ab   with --out: also saves out_nofibre.png, the same frame with GrassField3D.fibre_shading 0
#   GRASS_REST=ab    with --out: also saves out_rest.png, the blades in the path tracer's rest pose (IN_RT_REST on), and
#                    out_restvar.png, each blade as its shared rest variant through its RT_REST_TRANSFORM (the variants'
#                    binning error against out_rest.png; docs/ideas/grass.md, "Rest variants") and out_restfine.png
#                    (bins a thousand times finer: the transform alone, equal to out_rest.png). Use with --wind=0,0.
#   --undergrowth-edge  with --undergrowth: its edge from 1 m up, 3.5 m along it (--no-margin: no margin)
#   --no-rock-foot   with --rocks: the floor species without PlantSpecies.rock_foot
#   --undergrowth=bracken|bramble   a stand of it in the open meadow, framed from 5 m and 3 m up in side light; the sward
#                    thins under it (GrassField3D.undergrowth_field), unless --sward-shade=0
#   --far=0          without the plants' colour on the ground beyond their range (before/after)
#   --far            a high view over the land, to see plants thin out and the ground take over
#   --dolly          from that corner, walk in 0.3 m a frame (with --clip and --frames); --dolly=M walks M m a frame
#                    GRASS_DOLLY: each walking frame's wall time and the grass tiles it built
#   --terrain-material  the ground drawn with TerrainMaterial3D (its grass tint calls grass_ground())
#   --clearing       a closed wood with a clearing opened by VegetationField3D.density_mask, seen
#                    from 40 m up across its edge; --clearing=0 the same wood and camera, no mask
#   --lone           scattered open-grown trees over the meadow (no litter mat under a lone
#                    crown), seen from the --clearing camera
#   --far-cover      with --far-match: the far ground from the cover map (VegetationField3D.cover_grass) blended
#                    in as TerrainMaterial3D's far blend does, instead of grass_ground()'s far sward
#   --far-match      the default view twice, the blades out to 22-32 m and then the ground's far
#                    colour there instead (radius 10 m): prints both mean colours and their ratio
#                    (GRASS_VIEW_MATCH=0: without the live-view far match; GRASS_DIAG=viewtime: per-frame times)
#   --trample        a ball rolls and a walker strides through the grass, leaving trails
#   --far-grass[=off|rings]  a meadow to the horizon from 1.7 m (farmland ground): the far rings out to 250 m and
#                    the voxel shell past them (GrassField3D.far_rings, far_shell; off: neither, rings: no shell),
#                    prints ring blades, shell columns, tiles, build time,
#                    memory, primitives, draw calls and the frame time (docs/ideas/grass.md, "Far grass")
#   CROP_FAR_ONLY=1  with --crop: no tillers, the fields' far canopy everywhere (match its mean against
#                    the tillers' over the same ground, for crop_canopy_look())

var SIZE := 96.0
var GROUND := 0.0 # The ground's own extent when it runs past the plants' map (0: SIZE).
var test := false
var raster := false
var spp := 16
var pt_debug := 0
var raster_time := 0 # --raster-time[=N]: N live frames timed on the GPU before the still (see _time_raster()).
var realtime := 0.0 # --realtime[=S]: 1 spp, DLSS from S of the output, the frames timed (see the header).
# --pt-scale=S: path traced stills (not --realtime) through DLSS from S of the output instead of DLAA (1.0), so a
# reuse A/B sees the input Ray Reconstruction gets at a realtime scale. A shot key too. With --fixed-fps every launch
# reaches its first shot's still at the same moment (the clock stops there, see _process), so a launch per setting and
# a reference after it (--hold, --pt-scale=1, several frames of HOLD_SPP_MAX samples) give same-moment stills.
var pt_scale := 1.0
var time_frames := 240
var walk := 0.0 # --walk=M (GRASS_SHOT_KEYS).
var eye := "" # --eye=H:PITCH:AHEAD (GRASS_SHOT_KEYS).
var eye_home := Transform3D() # The camera's own place while a shot moves it by --eye.
var eye_moved := false
var walk_home := Vector3.INF # Where the walk started; the next shot starts there again.
var time_ci := 0.0 # --time-ci=TOL: see _timing_settled()
var _time_frames_set := false # --time-frames given (command line or shot): a fixed window
var frame_gen := false
var frame_gen_multiplier := 2
var reflex_mode := -1
var _shot_reflex_touched := false
var wind := Vector2(3, 1)
var weather := false
var storm_hours := 0.0
var fairy := false
var deer_bed := false # --deer-bed: GrassField3D.deer_beds
static var steep := false # --steep: a 35 degree hillside (GrassField3D.terracettes)
var frames := 20
var out := ""
var clip := ""
var clip_from := 20 # --clip-from=N: the first frame the clip saves (time for leaves and gusts to build up first).
var n := 0
var dm: TerrainDataMap3D
var grass: GrassField3D
var season_day := 0
var drought := false
var frost := false
var tundra := -99.0 # --tundra: the July mean, C (-99 off)
var snowy := false
var thin_snow := 0.0 # --thin-snow=D: a uniform fresh snowpack D m deep (100 kg/m3) on the snow globals, no SnowCover3D.
var seed_down := false
var pollen_cloud := false
var hay_days := -1.0
var hay_rain := 0.0 # --hay-rain=MM: rain on the cut grass while it lay
var flood := Vector2(-1, 10) # --flood: metres over the pond, days since
var season_map: WeatherMap3D
var bench_season := {}
var fog := false # --fog: PlantGenerator.make_flowering_grasses in the meadow.
var docs_view := OS.get_environment("GRASS_DOCS") == "1" # The bamboo shot's site frame for the species mix (see below).
var bamboo_mix: SpeciesMix # The shot's sward mix, to report placed against measured.
var bamboo_shot := false # --bamboo-shot: the bamboo meadow test shot (see the header).
var bamboo := false # --bamboo: PlantGenerator.make_bamboo groves in the meadow, with LeafFall3D tearing their leaves off.
var cam: Camera3D
var fails := 0
var trample := false
var layers := true
var crop_name := "" # --crop=wheat|barley|oats|rye
var crop_stage := 75.0
var crop_close := false
var crop_fields := false
var stubble_view := false # --fields=stubble: from 1.7 m at the stubble field's edge, over its swaths.
var close := false
var ruts_view := false
var ruts_worn := false
var ruts_ground: GroundSurface3D
var ruts_mud := false # --ruts=mud: clay thrown beside the left rut, muddy water splashed beside the right (mud round 7)
var ruts_aged := 0.0 # --ruts=aged[:scale]: kept, then read back by a new ground with this ruts_time_scale (weeks away)
var forest := false
var litter_wind := Vector2()
var grass_density := 0.0
var gpu_fill := true
var sun_yaw := 150.0
var sun_elev := 28.0
var sun_elev_set := false
var sun_right_set := false
var sun_right := 22.0 # --sun-right=D: with --bamboo-shot, the sun's heading right of the view.
var sun_node: DirectionalLight3D
var forest_in := false
var stand := "beech"
var stand_set := false
var no_floor := false
var no_sward := false
var undergrowth := ""
var grazed := false # --grazed: the tall grass grazed short (upland pasture).
var path_passes := 0.0 # --path: a worn path across the meadow, passes a year.
var burn_age := -1.0 # --burn=A: a burn scar A years old in the view.
var graze := -1.0 # --graze=P: a browse disc of pressure P in the view.
var deer_wood := -1.0 # --deer-wood=P: a clearing in real trees under browsing pressure P.
var trails_view := false # --trails
var deer_trees: Array = [] # Its TreeGenerator species (logs, stumps and saplings too): all kept out of the clearing.
var ug_dir := Vector3(0, 0, 1)
var mushroom_view := "" # --mushrooms[=name]: in the wood, close on a group of mushrooms (make_floor's).
var mounds_view := "" # --mounds[=meadow|wood]: PlantGenerator.make_mounds, from 1.6 m, a few metres off the nearest group.
var ug_edge := false # --undergrowth-edge: the stand's edge seen along it from 1 m up.
var no_rock_foot := false # --no-rock-foot: the floor species without their rock_foot.
var no_margin := false # --no-margin: undergrowth stands without their margin.
var rocks := 0 # --rocks=N: boulders in front of the camera.
var rocks_through := false # --rocks-through: the fields not told of them (blades and plants grow through).
var ug_field: VegetationField3D
var no_far := false
var far_view := false
var prims := false
var far_grass := 0 # --far-grass: 1 with the far rings and shell, 2 without (--far-grass=off), 3 rings only (=rings).
var far_mem0 := 0
var no_impostors := false
var clearing := -1 # -1 off, 0 the wood without its mask, 1 with it.
const CLEARING_C := Vector2(0.0, 24.0)
var dolly := false
var dolly_last_us := 0 # --dolly: the last walking frame's time and tile builds (GRASS_DOLLY lines).
var dolly_builds := Vector3i()
var dolly_step := 0.3
var swamp := false
var swamp_close := false
var ground_mat: ShaderMaterial
var turf: GrassField3D
var no_turf := false
var terrain_mat := false
var far_cover := false # --far-cover
var notex := false
var t_frames := 0
# --shots=FILE: several pictures of one built scene in one launch. Each non-empty line of FILE (# a comment) holds one
# shot's render arguments (GRASS_SHOT_KEYS), e.g. "--raster --taa --frames=40 --out=a.png" then "--frames=20
# --spp=64 --out=a_pt.png": the scene is built once from the command line, each later shot draws --frames more frames
# (path traced: and then until no surface waits) and saves. A key a line leaves out takes the command line's value.
# --set=<setting>:<value> (any number per line) changes a setting for that shot only; the next shot gets the launch's
# value back. Only settings the renderer reads every frame belong there (a restart setting needs its own launch).
# With --realtime every shot is timed (GRASS_REALTIME) and stays at 1 sample at the --realtime scale; each shot starts
# with "GRASS_SHOT i of N out=PATH", and tools/split_shot_log.py cuts the launch's log into one log per shot (named
# after its --out) for tools/perf_gate.py. Time A/Bs against each other in one launch, never against a lone launch,
# and not the first shot (it carries the scene's warm-up): start the file with a throwaway shot.
# Stills from different shots are not a pixel A/B: the plants and the sky keep moving from shot to shot (lavapipe,
# 7 Dec: two shots with the same settings differ by 8/255 on average over the grass), so gate such pairs with
# --min-psnr 0 and check the image with a frozen-frame comparison of its own.
# More per-shot keys, for realtime A/Bs of switches the renderer or the sky reads every frame: --realtime=S (DLSS scale),
# --time-frames=N, --sr-preset=X / --rr-preset=X (back to the launch's, or the driver's default '?'),
# --sky-params=name:value,... (the weather sky's parameters; the launch's put back after), --no-sky-view-table and
# --no-cell-mask (the weather map's). They apply from the second shot on (the first is built with the scene).
# --fg[=N] and --reflex=M (frame generation and Reflex, per frame) apply from the first shot on.
# --walk=M: with --realtime, the camera goes M m a frame (0.05: a walk at 30 fps) 3 m ahead and back through the timed
# frames, the same way in every shot: standing still leaves out all that a moving view makes new.
# --hold: not the first two shots (the scene moves until the first still is taken): the same moment as the shot before (wind, water and sky stopped), for a
# many-sample reference of a --pt-scale still, or with --realtime for a switch's on and off stills. Without it every shot starts at its own TIME, so the plants stand elsewhere.
# Its samples a frame stop at HOLD_SPP_MAX and the rest become more frames, which Ray Reconstruction gathers: a held
# frame of 32 samples at 2560x1440 is seconds of GPU work, and Windows resets a GPU that does not answer for 2 s.
const HOLD_SPP_MAX := 8
# --go: the clock, which stops at a still, runs again for this shot, so one launch can take several moments in motion. With
# --realtime it runs through the timed frames too: without it those show a scene whose wind, sky and leaves stand still.
# On the command line it holds for every shot but the held ones.
# --no-haze: WeatherMap3D.traced_haze off for this shot: what the sun's rays through the open air cost.
# --leaf-pixels=N: LeafFall3D.min_pixels for this shot. It works in a held shot too: the same leaves, drawn another way.
var _time_shot := 0 # the shot whose TIME this one uses: its own, or with --hold the last one without
# --eye=H:PITCH:AHEAD (with --shots): the camera H m over the ground, AHEAD m on from its place, looking PITCH degrees down along its
# heading (PITCH and AHEAD 0 when left out). --eye=1.65:15:4 is a player looking over the sward: grass fills the frame,
# where --bamboo-shot's own eye sits at 0.5 m and has about half sky. Prints GRASS_EYE with the height over the ground.
const GRASS_SHOT_KEYS := ["raster", "taa", "spp", "frames", "out", "set", "realtime", "time-frames", "sr-preset", "rr-preset", "sky-params", "no-sky-view-table", "no-cell-mask", "sky-vis", "cell-table", "no-sky-vis", "no-cell-table", "fg", "reflex", "pt-scale", "hide", "parts-thin", "parts-off", "plant-shader", "hold", "go", "leaf-pixels", "walk", "eye", "no-haze"]
var _shot_sky: ShaderMaterial # the weather sky, for sky-params
var _sky_switched := false # a shot switched the sky's shader: wait for its pipelines, then for the sky to settle
var _shot_wm: WeatherMap3D # the weather map, for no-sky-view-table / no-cell-mask
var _shot_sky_saved := {}
var _leaf_pixels := -1.0 # --leaf-pixels of this shot; -1: the leaves' own min_pixels
var _leaf_pixels_own := -1.0
var _go := OS.get_cmdline_user_args().has("--go")
var _sky_settled := false # the weather sky's first settle done (_time_realtime)
var _shot_cover_saved := -1.0 # the weather map's cloud_cover before a shot's sky-params cloud_cover
var _shot_set_saved := {} # setting path -> the launch's value, while a shot overrides it
var _shot_hidden: Array[Node3D] = [] # nodes a shot's --hide hid, shown again before the next shot
var _shots: Array = []
var _shot_i := 0
var _shot_cmd := {} # the render arguments as the command line gave them
var _shot_env: Environment
var under: GrassField3D
var cover: VegetationField3D
var far_match := false
var ambient := 1.0 # --ambient=k: the sky light's energy times k (a scene's sky may light far more than the bench's)
var sun_energy := 1.0 # --sun-energy=e: the sun's energy
var shadow_max := 0.0 # --shadow-max: the sun's shadow distance (0: the light's default)
var far_a := Color()
var far_w := Color()
var ball: StaticBody3D
var walker: Node3D
var t := 0.0
var phase := 0
var phase_t := 0.0
const BALL_R := 0.45
# Tall grass in patches (lawn-like short grass and clover between them).
const TALL_PATCH := 7.0
const TALL_COVER := 0.65

# A wet summer gale from +x (12 m/s at 2 m, soaked, 20 mm/h of rain), or calm and dry (storm false).
class StormWeather extends WorldWeather:
	var storm := true

	func _wind_at(_p: Vector3, _h: float) -> Vector3:
		return Vector3(12, 0, 0) if storm else Vector3(0.5, 0, 0)

	func _surface_wetness_at(_p: Vector3) -> float:
		return 1.0 if storm else 0.0

	func _rainfall_at(_p: Vector3) -> float:
		return 20.0 if storm else 0.0

	func _precipitation_at(_p: Vector3) -> float:
		return _rainfall_at(_p)


class Pond extends Node3D:
	func get_water_level() -> float:
		return -0.6

static var farmland := false # --fields: gently rolling farmland, no pond.
static var river := false # --river: a valley with a meandering channel, no pond.
# --river with env GRASS_RIVER_PLANTS=1: the river is the map's water and the pond plants grow along it, kept to its
# slow margins by the current rule (PlantSpecies.RULE_WATER_FLOW; GRASS_FLOW=0: the before frame, no current rule).
static var river_plants := false
var wet_sp: Array = []
static var bamboo_rise := false # The bamboo shot's meadow rising to the right (see height()); GRASS_DIAG=norise without.
var river_node: Node3D

static func river_x(z: float) -> float:
	return 2.5 * sin(z * 0.035)

static func height(x: float, z: float) -> float:
	if steep:
		# A grazed hillside rising up +z at about 35 degrees, a little rolling across.
		return 0.7 * z + 0.6 * sin(x * 0.07) + 0.3 * sin(z * 0.05 + x * 0.02) + 2.0
	if farmland:
		# Rolling farmland: swells several metres high, slopes up to about 10%.
		return 3.5 * sin(x * 0.028 + 0.6) * cos(z * 0.024) + 2.0 * sin((x - z) * 0.012) + 0.4 * sin(x * 0.06 + z * 0.05) + 6.0
	if river:
		# A channel 1.1 m deep and ~5 m wide, a floodplain rising 5% to the valley sides, falling 0.6% downstream (+z).
		var d := absf(x - river_x(z))
		var bed := -0.006 * z - 1.1
		return bed + 1.1 * smoothstep(1.5, 4.5, d) + 0.05 * maxf(d - 4.5, 0.0) + 0.25 * sin(x * 0.08) * cos(z * 0.06) * smoothstep(4.0, 10.0, d)
	var h := 0.6 * sin(x * 0.08) * cos(z * 0.06) + 0.4 * sin((x + z) * 0.05) + 0.02 * (x * x + (z + 12.0) * (z + 12.0)) / 40.0 - 0.6
	if bamboo_rise:
		# The bamboo shot's meadow rising to the right (the shot's eye stands at the groves' map's +x edge looking
		# along -z): in the clip (frame r0330) the sward's skyline climbs about evenly, 3.5 degrees from the frame's
		# centre to its right edge, 22 degrees out; the bench's own bowl gives 1.1, its rise 100 m off. A swell from
		# x 49 to 70 m (its shape drawn), 3.6 m high, solved for the 3.5 degrees from the 0.35 m lens with the rise
		# 50 to 90 m off: the meadow itself climbs across the right half, not a far hill at the edge (Paulo, 2 Dec).
		h += 3.6 * smoothstep(49.0, 70.0, x)
	return h

# Clips step a fixed time a frame. Shader TIME, wind and physics follow the wall clock otherwise, and a cloud
# frame takes about 20 s, so a clip jitters. With no --fixed-fps or --write-movie given to the engine, the bench
# runs itself again with --fixed-fps N (BENCH_WALL_CLOCK=1 keeps the real-time clock).
func _relaunch_fixed_fps(p_fps: int) -> bool:
	# The engine keeps the arguments it read to itself (OS.get_cmdline_args has none of them): Linux lists them all.
	var pf := FileAccess.open("/proc/self/cmdline", FileAccess.READ)
	var raw := pf.get_buffer(1 << 20) if pf else PackedByteArray()
	if raw.is_empty():
		push_warning("clip on the real-time clock: pass --fixed-fps %d to the engine (before the --)" % p_fps)
		return false
	var cl := PackedStringArray()
	var start := 0
	for i in raw.size():
		if raw[i] == 0:
			cl.append(raw.slice(start, i).get_string_from_utf8())
			start = i + 1
	cl.remove_at(0)
	if cl.has("--fixed-fps") or cl.has("--write-movie") or OS.get_environment("BENCH_WALL_CLOCK") == "1":
		return false
	var full := PackedStringArray(["--fixed-fps", str(p_fps)])
	full.append_array(cl)
	print("clip: running again with --fixed-fps %d" % p_fps)
	var output := []
	var code := OS.execute(OS.get_executable_path(), full, output, true)
	for o in output:
		printraw(o)
	get_tree().quit(code)
	return true

# Launch timeline (scene cache, docs/ideas/scene-cache.md): GRASS_T <what> t=<s since the engine started> frame=<n>, at
# the scene's setup, its first frames, every 10th frame until the shot, the path tracer's and the sky's readiness and
# the first saved frame, so a launch's minutes split into engine start, scene build, first frames and settling.
var _t_phase := 0 # 0 until the shot is ready, 1 until it is saved, 2 after
func _t(what: String) -> void:
	print("GRASS_T %s t=%.2f frame=%d" % [what, Time.get_ticks_msec() / 1000.0, n])

func _t_cache(what: String) -> void:
	if ClassDB.class_has_method("TerrainGenerator3D", "get_world_cache_stats"):
		print("GRASS_WORLD_CACHE %s %s" % [what, JSON.stringify(TerrainGenerator3D.get_world_cache_stats())])

# GRASS_HASH_SPECIES=1: an MD5 over every plant mesh of the cover's species (surface arrays, LOD index arrays, the
# materials' textures), so a launch that loads them from the world cache can be checked against one that grew them.
func _species_hash() -> String:
	var ctx := HashingContext.new()
	ctx.start(HashingContext.HASH_MD5)
	var seen := {}
	var meshes := []
	if cover and cover.biome:
		for sp in cover.biome.species:
			meshes.append_array(sp.meshes)
	for m in meshes:
		if not (m is ArrayMesh) or seen.has(m):
			continue
		seen[m] = true
		for si in m.get_surface_count():
			ctx.update(var_to_bytes(m.surface_get_arrays(si)))
			var mat: Material = m.surface_get_material(si)
			if mat is ShaderMaterial:
				for u in (mat as ShaderMaterial).shader.get_shader_uniform_list():
					var v = (mat as ShaderMaterial).get_shader_parameter(u.name)
					if v is Texture2D:
						ctx.update((v as Texture2D).get_image().get_data())
					elif not (v is Object):
						ctx.update(var_to_bytes(v))
	return "%d meshes %s" % [seen.size(), ctx.finish().hex_encode()]
# --no-blade-state: every field, also those made later.
func _no_blade_state(p_node: Node) -> void:
	if p_node is GrassField3D:
		p_node.blade_state = false

# --no-ray-shells: no field gives its tiles a path tracing sward shell (A/B with rendering/pathtracing/ray_proxies on).
func _no_ray_shells(p_node: Node) -> void:
	if p_node is GrassField3D:
		p_node.ray_shells = false

# --blade-wind-state: every field keeps only the wind per blade (step 3d), not its whole pose (3f).
func _blade_wind_state(p_node: Node) -> void:
	if p_node is GrassField3D:
		p_node.blade_pose_state = false

# --no-shadow-lods: every field, also those made later.
func _no_shadow_lods(p_node: Node) -> void:
	if p_node is GrassField3D:
		p_node.shadow_lods = false


func _ready() -> void:
	_bench_time(0.0) # TIME starts with the bench, not with the engine's boot frames.
	_t("ready")
	for a in OS.get_cmdline_user_args():
		if a == "--window=exclusive":
			DisplayServer.window_set_mode(DisplayServer.WINDOW_MODE_EXCLUSIVE_FULLSCREEN)
		elif a == "--window=borderless":
			var screen := DisplayServer.window_get_current_screen()
			DisplayServer.window_set_mode(DisplayServer.WINDOW_MODE_WINDOWED)
			DisplayServer.window_set_flag(DisplayServer.WINDOW_FLAG_BORDERLESS, true)
			DisplayServer.window_set_position(DisplayServer.screen_get_position(screen))
			DisplayServer.window_set_size(DisplayServer.screen_get_size(screen))
		if a.begins_with("--window="):
			print("GRASS_WINDOW %s mode=%d size=%s screen=%s" % [a.substr(9), DisplayServer.window_get_mode(), DisplayServer.window_get_size(), DisplayServer.screen_get_size()])
	if OS.get_cmdline_user_args().has("--pt-mesh-lod"):
		ProjectSettings.set_setting("rendering/pathtracing/mesh_lod", true)
	if OS.get_cmdline_user_args().has("--tet-cages"):
		ProjectSettings.set_setting("rendering/pathtracing/tet_cages", true)
	if OS.get_cmdline_user_args().has("--cage-sync"):
		ProjectSettings.set_setting("rendering/pathtracing/tet_cage_async_build", false)
	if OS.get_cmdline_user_args().has("--no-rc-before-material"):
		ProjectSettings.set_setting("rendering/pathtracing/radiance_cache_before_material", false)
	if OS.get_cmdline_user_args().has("--rc-every-bounce"):
		ProjectSettings.set_setting("rendering/pathtracing/radiance_cache_every_bounce", true)
	if OS.get_cmdline_user_args().has("--rc-off"):
		ProjectSettings.set_setting("rendering/pathtracing/radiance_cache", false)
	if OS.get_cmdline_user_args().has("--rc-per-frame"):
		ProjectSettings.set_setting("rendering/pathtracing/radiance_cache_per_frame", true)
	if OS.get_cmdline_user_args().has("--rt-unbudgeted"):
		for kv in [["dynamic_blas_max_operations", 100000], ["dynamic_blas_build_triangle_budget", 100000000], ["dynamic_blas_update_triangle_budget", 100000000]]:
			ProjectSettings.set_setting("rendering/pathtracing/" + kv[0], kv[1])
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--set="): # --set=<setting path>:<value>, e.g. --set=rendering/pathtracing/radiance_cache:0
			var kv := a.substr(6).split(":")
			ProjectSettings.set_setting(kv[0], str_to_var(kv[1]))
			if kv[0] == "rendering/textures/default_filters/texture_mipmap_bias":
				get_viewport().texture_mipmap_bias = float(kv[1]) # The window read the setting before this script ran.
	_follow_vrs_mode()
	if OS.get_environment("GRASS_DIAG").contains("nolod"):
		get_viewport().mesh_lod_threshold = 0.0 # Full meshes at every distance (to tell mesh LOD faults apart).
	if OS.get_environment("GRASS_BARE") == "0":
		# The before frame for drylands: the fields ignore the climate's bare soil patches (climate_bare).
		get_tree().node_added.connect(func(n: Node) -> void:
			if n is GrassField3D or n is VegetationField3D:
				n.climate_bare = false)
	for a in OS.get_cmdline_user_args():
		if a == "--test":
			test = true
			raster = true # Checks only: no need to path trace every frame.
		elif a == "--raster": raster = true
		elif a == "--no-instance-state": ProjectSettings.set_setting("rendering/gpu_driven/instance_state", false)
		elif a == "--no-instance-state-batched": ProjectSettings.set_setting("rendering/gpu_driven/instance_state_batched", false)
		elif a == "--no-mm-cull-batched": ProjectSettings.set_setting("rendering/gpu_driven/multimesh_cull_batched", false)
		elif a == "--no-color-skip-cutout": ProjectSettings.set_setting("rendering/gpu_driven/color_pass_skip_cutout", false)
		elif a == "--no-prepass-motion": ProjectSettings.set_setting("rendering/gpu_driven/prepass_motion_vectors", false)
		elif a == "--no-mm-cull": ProjectSettings.set_setting("rendering/gpu_driven/multimesh_culling", false)
		elif a == "--no-occlusion": ProjectSettings.set_setting("rendering/gpu_driven/occlusion_culling", false)
		elif a == "--no-mm-lod": ProjectSettings.set_setting("rendering/gpu_driven/multimesh_lod", false)
		elif a == "--no-mm-ranges": ProjectSettings.set_setting("rendering/gpu_driven/multimesh_visibility_range", false)
		elif a == "--no-clusters": ProjectSettings.set_setting("rendering/gpu_driven/cluster_culling", false)
		elif a == "--no-color-occlusion": ProjectSettings.set_setting("rendering/gpu_driven/color_pass_occlusion", false)
		elif a == "--no-prepass-occlusion": ProjectSettings.set_setting("rendering/gpu_driven/prepass_occlusion", false)
		elif a == "--no-visible-record-filter": ProjectSettings.set_setting("rendering/gpu_driven/visible_record_filter", false)
		elif a == "--no-color-motion": ProjectSettings.set_setting("rendering/gpu_driven/color_pass_motion_vectors", false)
		elif a == "--no-shadow-receiver-mask": ProjectSettings.set_setting("rendering/gpu_driven/shadow_receiver_mask", false)
		elif a == "--no-motion-previous-vertex": ProjectSettings.set_setting("rendering/gpu_driven/motion_previous_vertex", false)
		elif a == "--no-cluster-lod": ProjectSettings.set_setting("rendering/gpu_driven/cluster_lod", false)
		elif a == "--no-shadow-lods": get_tree().node_added.connect(_no_shadow_lods)
		elif a == "--no-blade-state": get_tree().node_added.connect(_no_blade_state)
		elif a == "--no-ray-shells": get_tree().node_added.connect(_no_ray_shells)
		elif a == "--blade-wind-state": get_tree().node_added.connect(_blade_wind_state)
		elif a == "--weather": weather = true
		elif a == "--fairy": fairy = true
		elif a == "--deer-bed": deer_bed = true
		elif a == "--steep": steep = true
		elif a.begins_with("--storm"): storm_hours = float(a.get_slice("=", 1)) if a.contains("=") else 1.0
		elif a == "--trample": trample = true
		elif a == "--layers=0": layers = false
		elif a.begins_with("--crop="):
			crop_name = a.substr(7)
			layers = false
		elif a.begins_with("--stage="): crop_stage = float(a.substr(8))
		elif a == "--crop-close":
			crop_close = true
			farmland = true # Crop to the horizon: no pond, no bench hills.
			SIZE = 640.0
		elif a == "--fields" or a == "--fields=stubble":
			stubble_view = a == "--fields=stubble"
			crop_fields = true
			farmland = true
			SIZE = 640.0 # Fields and the meadow round them to the horizon.
		elif a == "--close": close = true
		elif a.begins_with("--far-grass"):
			far_grass = 2 if a == "--far-grass=off" else (3 if a == "--far-grass=rings" else 1)
			farmland = true
			SIZE = 640.0
		elif a == "--ruts" or a.begins_with("--ruts=aged") or a == "--ruts=mud" or a == "--ruts=worn":
			ruts_view = true
			close = true
			ruts_mud = a == "--ruts=mud"
			ruts_worn = a == "--ruts=worn"
			if a.begins_with("--ruts=aged"):
				ruts_aged = 6e5 if a == "--ruts=aged" else float(a.substr(12))
		elif a == "--forest": forest = true
		elif a == "--swamp": swamp = true
		elif a == "--swamp=close":
			swamp = true
			swamp_close = true
		elif a == "--turf=0": no_turf = true
		elif a == "--floor=0": no_floor = true
		elif a == "--sward-shade=0": no_sward = true
		elif a.begins_with("--undergrowth="): undergrowth = a.substr(14)
		elif a.begins_with("--rocks="): rocks = int(a.substr(8))
		elif a == "--rocks-through": rocks_through = true
		elif a == "--no-margin": no_margin = true
		elif a == "--undergrowth-edge": ug_edge = true
		elif a == "--grazed": grazed = true
		elif a == "--fog": fog = true
		elif a == "--bamboo": bamboo = true
		elif a == "--bamboo-shot":
			bamboo = true
			bamboo_shot = true
			# The meadow across to the clip's far trees: the frame's eye stands at the groves' 96 m map's edge looking
			# out over open meadow, so the ground (not the groves' map) runs on to carry the coppice there.
			GROUND = 176.0
			bamboo_rise = not OS.get_environment("GRASS_DIAG").contains("norise")
		elif a == "--path": path_passes = 3000.0
		elif a.begins_with("--path="): path_passes = float(a.get_slice("=", 1))
		elif a.begins_with("--burn="): burn_age = float(a.get_slice("=", 1))
		elif a.begins_with("--graze="): graze = float(a.get_slice("=", 1))
		elif a == "--no-rock-foot": no_rock_foot = true
		elif a == "--far=0": no_far = true
		elif a == "--far": far_view = true
		elif a == "--prims": prims = true
		elif a == "--far-match": far_match = true
		elif a.begins_with("--shadow-max="): shadow_max = float(a.substr(13))
		elif a.begins_with("--ambient="): ambient = float(a.substr(10))
		elif a.begins_with("--sun-energy="): sun_energy = float(a.substr(13))
		elif a == "--impostors=0": no_impostors = true
		elif a == "--lone":
			forest = true
			clearing = 2
		elif a == "--trails": trails_view = true
		elif a == "--taa": get_viewport().use_taa = true
		elif a.begins_with("--deer-wood="):
			deer_wood = float(a.get_slice("=", 1))
			graze = deer_wood
			forest = true
			stand = "beech"
			stand_set = true
			clearing = 1
			SIZE = 144.0 # The wood all round to the eye's horizon.
		elif a == "--clearing" or a == "--clearing=0":
			forest = true
			clearing = 0 if a.ends_with("=0") else 1
		elif a == "--dolly" or a.begins_with("--dolly="):
			far_view = true
			dolly = true
			if a.contains("="):
				dolly_step = float(a.get_slice("=", 1))
		elif a == "--terrain-material": terrain_mat = true
		elif a == "--far-cover": far_cover = true
		elif a == "--forest=in":
			forest = true
			forest_in = true
		elif a == "--notex": notex = true
		elif a.begins_with("--mushrooms"): mushroom_view = a.substr(12) if a.length() > 12 else "any"
		elif a.begins_with("--mounds"):
			mounds_view = a.substr(9) if a.length() > 9 else "meadow"
			if mounds_view == "wood":
				forest = true
				stand = "spruce"
		elif a.begins_with("--grass-density="): grass_density = float(a.substr(16))
		elif a == "--cpu-fill": gpu_fill = false
		elif a.begins_with("--sun-yaw="): sun_yaw = float(a.substr(10))
		elif a.begins_with("--sun-elev="):
			sun_elev = float(a.substr(11))
			sun_elev_set = true
		elif a.begins_with("--sun-right="):
			sun_right = float(a.substr(12))
			sun_right_set = true
		elif a.begins_with("--litter-wind="):
			var lw := a.substr(14).split(",")
			litter_wind = Vector2(float(lw[0]), float(lw[1]))
		elif a.begins_with("--stand="):
			stand = a.substr(8)
			stand_set = true
			forest = true
		elif a.begins_with("--day="): season_day = int(a.substr(6))
		elif a == "--drought": drought = true
		elif a == "--frost": frost = true
		elif a == "--snowy": snowy = true
		elif a.begins_with("--thin-snow="):
			thin_snow = float(a.get_slice("=", 1))
			# The world tier of the snow globals (material.cpp snow_pack_at()): r depth m, g albedo, b melt, a density / 1000.
			var si := Image.create(4, 4, false, Image.FORMAT_RGBAF)
			si.fill(Color(thin_snow, 0.85, 0.0, 0.1))
			RenderingServer.global_shader_parameter_set("snow_world_map", ImageTexture.create_from_image(si))
			RenderingServer.global_shader_parameter_set("snow_world_rect", Vector4(-5000.0, -5000.0, 10000.0, 10000.0))
		elif a == "--seed-down": seed_down = true
		elif a == "--pollen-cloud": pollen_cloud = true
		elif a.begins_with("--hay="): hay_days = float(a.get_slice("=", 1))
		elif a.begins_with("--hay-rain="): hay_rain = float(a.get_slice("=", 1))
		elif a == "--river": river = true
		elif a.begins_with("--floor-scans"):
			# --floor-scans[=DIR]: the scanned forest floor and moss detail (VegetationField3D.load_floor_scans) from DIR
			# (default the landscape bench's fetched art); --floor-scans=0 without.
			var fdir := a.get_slice("=", 1) if a.contains("=") else ProjectSettings.globalize_path("res://../landscape/art/terrain_layers")
			if fdir != "0" and ClassDB.class_has_method("VegetationField3D", "load_floor_scans"):
				print("GRASS_FLOOR_SCANS %d from %s" % [VegetationField3D.load_floor_scans(fdir), fdir])
		elif a.begins_with("--flood="):
			var fp := a.substr(8).split(",")
			flood = Vector2(float(fp[0]), float(fp[1]) if fp.size() > 1 else 10.0)
		elif a.begins_with("--spp="): spp = int(a.substr(6))
		elif a.begins_with("--pt-debug="): pt_debug = int(a.substr(11))
		elif a.begins_with("--clusters="): ProjectSettings.set_setting("rendering/pathtracing/cluster_acceleration_structures", a.substr(11) != "0")
		elif a == "--realtime": realtime = 0.5
		elif a.begins_with("--realtime="): realtime = float(a.substr(11))
		elif a.begins_with("--pt-scale="): pt_scale = float(a.substr(11))
		elif a.begins_with("--time-frames="):
			time_frames = int(a.substr(14))
			_time_frames_set = true
		elif a.begins_with("--walk="): walk = float(a.substr(7))
		elif a.begins_with("--eye="): eye = a.substr(6)
		elif a.begins_with("--time-ci="): time_ci = float(a.substr(10))
		elif a == "--raster-time": raster_time = 8
		elif a.begins_with("--raster-time="): raster_time = int(a.substr(14))
		elif a == "--fg": frame_gen = true
		elif a.begins_with("--fg="):
			frame_gen = true
			frame_gen_multiplier = int(a.substr(5))
		elif a.begins_with("--reflex="): reflex_mode = int(a.substr(9))
		elif a.begins_with("--frames="): frames = int(a.substr(9))
		elif a == "--tundra": tundra = 6.0
		elif a.begins_with("--tundra="): tundra = float(a.substr(9))
		elif a.begins_with("--out="): out = a.substr(6)
		elif a.begins_with("--clip="): clip = a.substr(7)
		elif a.begins_with("--clip-from="): clip_from = int(a.substr(12))
		elif a.begins_with("--wind="):
			var p := a.substr(7).split(",")
			wind = Vector2(float(p[0]), float(p[1]))
	if not clip.is_empty() and _relaunch_fixed_fps(30):
		return
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--shots="):
			if not _load_shots(a.substr(8)):
				get_tree().quit(2)
				return
	if season_day > 0:
		season_map = WeatherMap3D.new()
		season_map.name = "Season"
		if drought:
			var rc := ClimateRecipe.new()
			rc.precipitation = 300.0
			rc.precipitation_seasonality = 0.9
			rc.precipitation_peak_month = 0
			season_map.climate = rc
		if frost:
			var rf := ClimateRecipe.new()
			rf.temperature_january = -8.0
			rf.temperature_july = 18.0
			rf.precipitation = 120.0 # A dry continental winter: hard frost on bare ground, no snow to hide it.
			rf.precipitation_seasonality = 0.9
			rf.precipitation_peak_month = 6
			season_map.climate = rf
		if tundra > -90.0:
			var rt := ClimateRecipe.new()
			rt.temperature_january = tundra - 24.0
			rt.temperature_july = tundra
			rt.precipitation = 450.0
			season_map.climate = rt
		if snowy:
			var rs := ClimateRecipe.new()
			rs.temperature_january = -6.0
			rs.temperature_july = 18.0
			rs.precipitation = 1100.0
			season_map.climate = rs
		season_map.season_day = season_day
		add_child(season_map)
		bench_season = season_map.get_season()
		print("GRASS_DAY %d %s" % [season_day, str(bench_season)])
	var gext := maxf(SIZE, GROUND)
	var w := int(gext) + 1
	var data := PackedFloat32Array()
	data.resize(w * w)
	for z in w:
		for x in w:
			data[z * w + x] = height(x - gext * 0.5, z - gext * 0.5)
	var shape := HeightMapShape3D.new()
	shape.map_width = w
	shape.map_depth = w
	shape.map_data = data
	var body := StaticBody3D.new()
	var cs := CollisionShape3D.new()
	cs.shape = shape
	body.add_child(cs)
	add_child(body)
	var pond := Pond.new()
	pond.name = "Pond"
	if not river:
		add_child(pond)
	else:
		_add_river()
	if flood.x >= 0.0:
		var fs := FloodMarkStub.new()
		fs.peak = pond.get_water_level() + flood.x
		fs.days = flood.y
		WorldContracts.add_water_stub(fs)
	dm = TerrainDataMap3D.new()
	dm.name = "Map"
	dm.size = SIZE
	dm.resolution = 192
	river_plants = river and OS.get_environment("GRASS_RIVER_PLANTS") == "1"
	dm.water_sources = [NodePath("../River")] if river_plants else ([] if river else [NodePath("../Pond")])
	add_child(dm)
	grass = GrassField3D.new()
	if OS.get_environment("GRASS_STILL") == "1":
		grass.still_shot = true
	grass.name = "Grass"
	if hay_days >= 0.0:
		grass.hay_meadows = [{"polygon": PackedVector2Array([Vector2(-90, -90), Vector2(90, -90), Vector2(90, 90), Vector2(-90, 90)]), "row_angle": 0.35, "days": hay_days, "rain": hay_rain}]
	grass.fallback_wind = wind
	grass.far_match_view = OS.get_environment("GRASS_VIEW_MATCH") != "0" # 0: without the live-view far match.
	if OS.get_environment("GRASS_RADIUS") != "":
		grass.radius = float(OS.get_environment("GRASS_RADIUS")) # Which level of detail the far-match region sees.
	if grazed:
		grass.blade_height = Vector2(0.05, 0.14) # Grazed pasture: bracken stands over a short sward.
	if bamboo_shot:
		# The reference's sward: a tall rank meadow of long arching leaves, the camera at 0.5 m inside it (cogon
		# grass, Imperata cylindrica: leaves 3 to 100 cm by 2 to 20 mm, culms to 1.2 m, Kew GrassBase; basal leaves
		# 1 to 2 cm wide, plants to 1 m, Howard 2005, USDA FEIS).
		grass.blade_height = Vector2(0.3, 0.8)
		grass.blade_width = 0.015
		grass.blade_arch = 0.75
		grass.lean = 0.55
		grass.blade_segments = 6
		grass.base_color = Color(0.04, 0.08, 0.025) # Dark at the foot, yellow-green at the lit tips (the clip's sward).
		grass.tip_color = Color(0.3, 0.42, 0.1)
	if grass_density > 0.0:
		grass.density = grass_density
	if OS.get_environment("GRASS_DIAG").contains("vf1"):
		grass.view_facing = 1.0
	grass.gpu_fill = gpu_fill
	if crop_name != "":
		grass.crop = {"wheat": GrassField3D.CROP_WHEAT, "barley": GrassField3D.CROP_BARLEY, "oats": GrassField3D.CROP_OATS, "rye": GrassField3D.CROP_RYE}[crop_name]
		grass.crop_stage = crop_stage
		grass.density = grass_density if grass_density > 0.0 else 400.0
		grass.drill_angle = deg_to_rad(20.0)
		grass.radius = 24.0
		grass.tile_size = 1.0 if crop_name == "oats" else 1.25 # Under the path tracer's merged BLAS cap (65536 triangles) at 400 tillers per m2.
		if crop_close:
			# One field over the whole map: past the tillers the ground carries the crop's own far canopy.
			var e := SIZE * 0.5 - 1.0
			# Oats: the field's edge just ahead, so the first panicles stand against the sky.
			var ez := 19.3 if crop_name == "oats" else e
			grass.fields = [{"polygon": PackedVector2Array([Vector2(-e, -e), Vector2(e, -e), Vector2(e, ez), Vector2(-e, ez)]), "drill_angle": deg_to_rad(20.0), "stage": crop_stage, "tramline_spacing": 0.0, "headland": 0.0}]
		if crop_fields:
			grass.radius = 50.0
			grass.density = grass_density if grass_density > 0.0 else 450.0 # Closed stands, as drilled (450 to 600 tillers per m2).
			# Three fields with grass margins between them: ripe wheat, wheat at stem elongation drilled
			# across it, harvested stubble behind.
			grass.fields = [
				# Old field boundaries: no two sides parallel, edges that bend where a hedge or track ran.
				{"polygon": PackedVector2Array([Vector2(-60, -3), Vector2(-31, 1), Vector2(-5, -1), Vector2(-3, -27), Vector2(-7, -57), Vector2(-38, -61), Vector2(-71, -52), Vector2(-68, -25)]), "drill_angle": deg_to_rad(92.0), "stage": crop_stage, "tramline_spacing": 24.0, "headland": 8.0},
				{"polygon": PackedVector2Array([Vector2(4, 0), Vector2(33, -4), Vector2(61, -2), Vector2(70, -33), Vector2(63, -64), Vector2(30, -59), Vector2(5, -60), Vector2(2, -30)]), "drill_angle": deg_to_rad(8.0), "stage": 37.0, "tramline_spacing": 24.0, "headland": 8.0},
				{"polygon": PackedVector2Array([Vector2(-72, -66), Vector2(-20, -68), Vector2(30, -66), Vector2(71, -70), Vector2(80, -98), Vector2(66, -121), Vector2(10, -114), Vector2(-48, -118), Vector2(-79, -96)]), "drill_angle": deg_to_rad(-30.0), "stage": 99.0, "tramline_spacing": 24.0, "headland": 0.0},
			]
	if far_grass > 0:
		grass.far_rings = far_grass != 2
		grass.far_shell = far_grass == 1
		far_mem0 = OS.get_static_memory_usage()
	add_child(grass)
	grass.data_map = grass.get_path_to(dm)
	if bamboo_shot and GROUND > SIZE:
		# The sward runs on over the ground past the groves' map (the meadow rising on the right is sward, not bare
		# ground): its own map over the whole ground, at the plants' 0.5 m cells, baked with the plants' at frame 2.
		grass.data_map = grass.get_path_to(_ground_map(false))
	if crop_fields:
		# The meadow round the fields (it keeps out of them by itself).
		var meadow := GrassField3D.new()
		meadow.name = "Meadow"
		meadow.fallback_wind = wind
		meadow.radius = 50.0
		add_child(meadow)
		meadow.data_map = meadow.get_path_to(dm)
	if season_map:
		grass.season_source = grass.get_path_to(season_map)
		if snowy:
			print("GRASS_MELT ", grass.get_snowmelt_at(Vector3(0, height(0.0, 0.0), 0)))
	if layers:
		var tall := PlantSpecies.new()
		tall.patch_scale = TALL_PATCH
		tall.patch_cover = TALL_COVER
		tall.patch_seed = 5
		grass.rules = tall
		# Undercoat (the carpet): short two-segment blades, dense and near only.
		under = GrassField3D.new()
		under.name = "Undercoat"
		under.fallback_wind = wind
		under.blade_segments = 2
		under.blade_height = Vector2(0.06, 0.18)
		under.blade_width = 0.02
		under.density = 640.0
		under.radius = 14.0
		under.tile_size = 4.0
		under.clump_size = 0.5
		under.lean = 0.5
		under.base_color = Color(0.1, 0.2, 0.05)
		under.tip_color = Color(0.38, 0.52, 0.16)
		under.dryness = 0.35
		# The ground under the carpet is the sward's base (GrassField3D.get_ground_shader_code()):
		# the blades' root colour, streaks and thatch, so a gap shows more grass, not soil.
		under.ground_tint = Color(0.05, 0.085, 0.025, 1.0)
		grass.ground_tint_enabled = false # The undercoat grows everywhere, so it owns the tint.
		under.hay_meadows = grass.hay_meadows # Every layer of the sward is mown.
		add_child(under)
		if season_map:
			under.season_source = under.get_path_to(season_map)
		under.data_map = under.get_path_to(dm)
		# Turf: a third, very dense and very short grid near the camera only (Serious Sam 4's
		# overlapped density grids), where gaps between the longer blades show the most.
		turf = GrassField3D.new()
		turf.name = "Turf"
		turf.fallback_wind = wind
		turf.blade_segments = 1
		turf.blade_height = Vector2(0.03, 0.07)
		turf.blade_width = 0.012
		turf.density = 1600.0
		turf.radius = 5.0
		turf.tile_size = 2.0
		turf.clump_size = 0.3
		turf.lean = 0.6
		turf.base_color = Color(0.08, 0.16, 0.04)
		turf.tip_color = Color(0.3, 0.42, 0.12)
		turf.dryness = 0.35
		turf.ground_tint_enabled = false
		turf.hay_meadows = grass.hay_meadows
		add_child(turf)
		if season_map:
			turf.season_source = turf.get_path_to(season_map)
		turf.data_map = turf.get_path_to(dm)
		turf.visible = not no_turf
		cover = VegetationField3D.new()
		if "flower_drifts" in cover and OS.get_cmdline_user_args().has("--flower-drifts=0"):
			cover.flower_drifts = false # --flower-drifts=0: every flower in single-scale patches only (the before frame)
		cover.far_volume = false # Not under test here.
		cover.name = "Cover"
		cover.populate_on_ready = false
		cover.tile_size = 4.0
		if OS.get_cmdline_user_args().has("--no-draw-blocks") and "draw_block_size" in cover:
			cover.draw_block_size = 0.0 # --no-draw-blocks: every streamed tile its own cells (the A/B baseline)
		cover.biome = _cover_biome()
		if flood.x >= 0.0 or river:
			var fsp: Array[PlantSpecies] = []
			# Ahead of the ground cover: wrack lies over the sward, which keeps clear of it, not the reverse.
			fsp.assign(PlantGenerator.make_flood_wrack(3, true, {"flood_age": (flood.y if not river else 40.0) / 365.25}))
			fsp.append_array(cover.biome.species)
			if not river:
				print("GRASS_FLOOD peak %.2f" % (-0.6 + flood.x))
			cover.biome.species = fsp
		if OS.get_environment("GRASS_STILL") == "1":
			cover.still_shot = true # Still shots: stop streaming once settled.
		cover.forest_floor_enabled = not no_floor
		cover.litter_wind = litter_wind
		if clearing >= 0:
			_set_clearing()
		add_child(cover)
		cover.data_map = cover.get_path_to(dm)
		if bamboo:
			# The groves' leaves torn off in the gusts (LeafFall3D reads the field's crowns and the shared wind).
			var lf := LeafFall3D.new()
			lf.name = "LeafFall"
			lf.wind_shed = 80.0
			lf.shed_rate = 3.0 # A gale stripping the groves: at 0.05 only about 10 leaves a frame left 670 crowns, and a 12 m/s wind takes a leaf across the frame in half a second (the scene sets its own).
			if bamboo_shot:
				# At 7 m/s the gusts tear about a tenth as many as at 12 (wind_shed's cube): the clip's steady stream.
				# Fitted to the clip (no measured shedding rate for bamboo in a gale was found): in a sky patch right of
				# the grove (x 200-320, y 80-260 of 324 x 576) the clip shows 13 leaves on average over 16 frames
				# (r0001..r0751, every 50th; dark specks 2 to 40 px against the median-filtered sky), the shot 1 to 2 at
				# 20, so about 8 times as many.
				lf.shed_rate = 160.0
				# The budget on the groves round the eye (the near grove's leaves cross the frame), not spread over every
				# crown out to 60 m where most leaves are a pixel or out of view.
				lf.range = 30.0
				lf.max_leaves = 12000
			add_child(lf)
			lf.vegetation_field = lf.get_path_to(cover)
			_shot_leaf_pixels()
		if far_cover:
			# The terrain's far cover map from the sward's layers (tall patches over the undercoat).
			cover.cover_map_enabled = true
			cover.cover_grass = cover.get_path_to(grass)
			cover.cover_grass_layers = [cover.get_path_to(under)]
		if forest:
			# The sward stays out from under the crowns.
			for g in [grass, under, turf]:
				var r: PlantSpecies = g.rules if g.rules else PlantSpecies.new()
				# A wide fade: the sward thins out over a few metres under the crown edge.
				r.set_rule_range(PlantSpecies.RULE_SHADE, Vector2(0.0, 0.3))
				r.set_rule_fade(PlantSpecies.RULE_SHADE, 0.4)
				g.rules = r
				g.canopy_field = g.get_path_to(cover)
				g.undergrowth_field = g.get_path_to(cover) # Thinned under the bracken and bramble stands.
		if graze >= 0.0:
			var st: WorldStand = WorldContracts.get_stand()
			st.clear_browse()
			if deer_wood >= 0.0:
				st.add_browse(Vector3(CLEARING_C.x, 0.0, CLEARING_C.y), 60.0, deer_wood, 1.8) # The clearing and the wood round it.
			else:
				st.add_browse(Vector3(24.0, 0.0, 22.0) if far_view else Vector3(5.0, 0.0, 14.0), 6.5, graze, 1.8)
		if trails_view:
			_set_trails.call_deferred()
		if burn_age >= 0.0:
			var scar := WorldBurnScar3D.new()
			scar.age_years = burn_age
			scar.size = Vector2(20, 12)
			scar.position = Vector3(24.0, 0.0, 22.0) if far_view else Vector3(3.0, 0.0, 9.0)
			add_child(scar)
		if path_passes > 0.0:
			# A footpath from beside the camera, bending away over the meadow: a line of points
			# along a gentle S, 1.2 m trodden width.
			var pts := PackedVector3Array()
			for k in 40:
				var t := k / 39.0
				var z := lerpf(23.0, -40.0, t)
				pts.append(Vector3(5.5 - 7.0 * t + 2.5 * sin(t * 5.0), 0.0, z))
			var worn := [{"points": pts, "width": 1.2, "passes": path_passes}]
			for g in [grass, under, turf]:
				if g:
					g.paths = worn
			cover.paths = worn
		if undergrowth != "" and not forest:
			# One undergrowth species in the open meadow, in irregular stands (its patches).
			var usp := PlantSpecies.new()
			var bramble := undergrowth == "bramble"
			usp.meshes = _variants(PlantGenerator.PRESET_BRAMBLE if bramble else PlantGenerator.PRESET_BRACKEN, 4)
			usp.spacing = 1.2 if bramble else 0.6
			usp.footprint = 0.0
			usp.density = 0.95
			# Open-ground bracken grows tall (1.5 to 2 m in full light), well above the sward.
			usp.scale_range = Vector2(1.4, 1.8) if not bramble else Vector2(1.0, 1.3)
			usp.patch_scale = 9.0
			usp.patch_cover = 0.22
			usp.patch_seed = 71
			usp.sward_shade = 0.0 if no_sward else (0.7 if bramble else 0.85)
			# Its litter under the stands, as PlantGenerator.make_floor() sets it (dead fronds, leaf litter).
			if not no_sward:
				usp.litter_color = Color(0.17, 0.105, 0.05, 0.7) if bramble else Color(0.30, 0.13, 0.045, 0.95)
			# The stand's margin, as make_floor() sets it (--no-margin: every plant full size, upright).
			if not no_margin:
				usp.margin_width = 2.0 if bramble else 3.0
				usp.margin_scale = 0.7 if bramble else 0.55
				usp.margin_lean = 15.0 if bramble else 20.0
			var ub := Biome.new()
			ub.species = [usp]
			ug_field = VegetationField3D.new()
			ug_field.far_volume = false # Not under test here.
			ug_field.name = "Undergrowth"
			ug_field.populate_on_ready = false
			ug_field.tile_size = 8.0
			ug_field.biome = ub
			add_child(ug_field)
			ug_field.data_map = ug_field.get_path_to(dm)
			for g in [grass, under, turf]:
				if g:
					g.undergrowth_field = g.get_path_to(ug_field)
	else:
		grass.view_facing = 0.0
		grass.ground_tint_enabled = false
	if storm_hours > 0.0:
		WorldContracts.set_weather(StormWeather.new())
		grass.advance_lodging.call_deferred(storm_hours * 3600.0)
	if weather:
		# One weather system: with --day the season's map is the weather too (two maps drew two cloud decks, the
		# sky from one and the sun's cloud shadow from the other).
		var wm: WeatherMap3D = season_map if season_map else WeatherMap3D.new()
		wm.wind_speed = wind.length()
		# --no-cover-map: the sky computes its cover noises per sample (A/B cost check, issue 435).
		wm.cloud_cover_map = not OS.get_cmdline_user_args().has("--no-cover-map")
		wm.sky_view_table = not OS.get_cmdline_user_args().has("--no-sky-view-table")
		wm.cloud_cell_mask = not OS.get_cmdline_user_args().has("--no-cell-mask")
		wm.cloud_sky_vis = not OS.get_cmdline_user_args().has("--no-sky-vis")
		wm.cloud_cell_table = not OS.get_cmdline_user_args().has("--no-cell-table")
		_shot_wm = wm
		if bamboo_shot:
			# The clouds thread's bamboo sky (30 Nov, tested raster and path traced): a backlit stratocumulus deck.
			# cloud_wind_stretch 3: at 7 m/s the deck drawn out to the measured most, 3 times along the wind.
			wm.cloud_regime_from_weather = false
			wm.cloud_cover = 0.65 # Broken: the reference's blue gaps and bright band under the deck.
			wm.cloud_type = 0.3
			wm.cloud_variation = 0.5
			wm.cloud_scale = 15000.0
			wm.cloud_density = 1.5
			wm.mid_cloud_cover = 0.0
			wm.humidity = 0.6
			wm.cloud_wind_stretch = 3.0
			wm.eddy_size = 8.0
			# No valley fog: the shot's eye stands in the low ground by the bench pond, where the fog pools a metre deep
			# and hid every grove past 15 m (the clip's haze is a thin veil far off, not a fog bank round the eye).
			wm.valley_fog = false
			# A shower's rain curtains for the haze at the far trees' feet (placed below; GRASS_DIAG=noshower without).
			# A storm (add_storm) was tried first: its rain core is kilometres wide, so it greyed the whole sky, rained
			# 10 mm/h on the eye and its outflow stripped the groves; the shower cell (add_shower) has none of that.
			wm.rain_curtains = not OS.get_environment("GRASS_DIAG").contains("noshower")
			if OS.get_environment("GRASS_DIAG").contains("noaerosol"):
				wm.aerosol_haze = false
		# --sky-params=cloud_cover:X goes to the weather map: it pushes its own cover to the sky every update (a
		# quarter second), so a cover set on the sky alone lasted only to the first one.
		for a in OS.get_cmdline_user_args():
			if a.begins_with("--sky-params="):
				for pair in a.substr(13).split(","):
					if pair.begins_with("cloud_cover:"):
						wm.cloud_cover = float(pair.split(":")[1])
		if wm != season_map:
			add_child(wm)
		else:
			wm.snap_to_settings() # Already running for the season: take the weather now, not over its 10 min easing.

	# Soil, tinted towards the grass where grass grows (GrassField3D.get_ground_shader_code()).
	var gm := ShaderMaterial.new()
	var gs := Shader.new()
	gs.code = "shader_type spatial;\n" + GrassField3D.get_climate_shader_code() + GrassField3D.get_ground_shader_code() + """
varying vec3 wp;
// --far-cover: TerrainMaterial3D's far blend over the cover map, from far_from metres.
global uniform sampler2D terrain_cover_map : hint_default_black, filter_linear;
global uniform vec4 terrain_cover_rect;
uniform float far_from = 1e9;
// Under the crowns grass_ground() lays the forest floor's litter (VegetationField3D's
// forest_floor_* globals): leaves, needles and moss by the stand above.
void vertex() { wp = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz; }
void fragment() {
	// Bare ground: a brown loam (worn paths show it), dull.
	vec3 a = vegetation_far(wp, grass_ground(wp, vec3(0.13, 0.1, 0.065)), CAMERA_POSITION_WORLD);
	float spec = grass_ground_specular(wp, 0.3);
	float t = smoothstep(far_from, far_from + 2.0, length(wp - CAMERA_POSITION_WORLD));
	vec2 cuv = (wp.xz - terrain_cover_rect.xy) / max(terrain_cover_rect.zw, vec2(1e-3));
	if (terrain_cover_rect.z > 0.0 && t > 0.0 && all(greaterThanEqual(cuv, vec2(0.0))) && all(lessThanEqual(cuv, vec2(1.0)))) {
		vec4 cv = textureLod(terrain_cover_map, cuv, 0.0);
		vec3 cs = cv.rgb;
		vec3 cl = mix(cs / 12.92, pow((cs + 0.055) / 1.055, vec3(2.4)), step(vec3(0.04045), cs));
		vec2 to = wp.xz - grass_ground_view.xz;
		if (grass_ground_sun.z > 0.0 && length(to) > 1e-3) {
			float c1 = dot(normalize(to), grass_ground_sun.xy);
			cl *= max(1.0 + grass_ground_sun.z * (grass_ground_far_lobe1.rgb * c1 + grass_ground_far_lobe2.rgb * (2.0 * c1 * c1 - 1.0)), vec3(0.1));
		}
		cl *= grass_ground_far_scale.rgb;
		a = mix(a, mix(a, cl, cv.a), t);
		spec = mix(spec, mix(0.5, 0.1, cv.a), t);
	}
	ALBEDO = a;
	ROUGHNESS = 0.95;
	SPECULAR = spec;
	AO = grass_ground_ao(wp); // The sky through the sward over it (raster only).
}
"""
	gm.shader = gs
	ground_mat = gm
	var ground := MeshInstance3D.new()
	ground.mesh = _ground_mesh()
	ground.material_override = gm
	if terrain_mat:
		ground.material_override = TerrainMaterial3D.new()
		if OS.get_cmdline_user_args().has("--no-ground-bounce-lod"):
			ground.material_override.bounce_lod = false
	add_child(ground)
	if ruts_view:
		ground.position.y = -0.2 # Under the GroundSurface3D's own ground, which carries the ruts.
	var water := MeshInstance3D.new()
	var wp := PlaneMesh.new()
	wp.size = Vector2(SIZE, SIZE)
	var wmat := StandardMaterial3D.new()
	wmat.albedo_color = Color(0.05, 0.12, 0.15)
	wmat.roughness = 0.05
	wp.material = wmat
	water.mesh = wp
	water.position.y = -0.6
	if deer_wood < 0.0: # The deer wood's view looks away from the pond: no lake plane to the horizon.
		add_child(water)
	var env := Environment.new()
	_shot_env = env
	# A sky, not a flat colour: raster ambient and path traced sky light then come from the same place.
	var sky := Sky.new()
	var psm := ProceduralSkyMaterial.new()
	sky.sky_material = psm
	if deer_wood >= 0.0:
		# Below the horizon the wood goes on: a dark wood floor, not a grey void.
		psm.ground_horizon_color = Color(0.1, 0.12, 0.07)
		psm.ground_bottom_color = Color(0.06, 0.05, 0.03)
	if farmland:
		# The sky's ground half as the land round the farm, not a dark void below the map's edge.
		psm.ground_horizon_color = psm.sky_horizon_color
		psm.ground_bottom_color = Color(0.17, 0.22, 0.12)
		psm.ground_curve = 0.3
	env.background_mode = Environment.BG_SKY
	env.sky = sky
	env.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
	env.ambient_light_energy = ambient
	env.tonemap_mode = Environment.TONE_MAPPER_LINEAR if far_match else Environment.TONE_MAPPER_AGX # Linear: colours compare as they are.
	env.pathtracing_enabled = not raster
	env.pathtracing_sky_shader_enabled = true
	if realtime > 0.0:
		spp = 1
		get_viewport().scaling_3d_mode = Viewport.SCALING_3D_MODE_DLSS
		get_viewport().scaling_3d_scale = realtime
		_frame_gen_params(frame_gen_multiplier, reflex_mode)
		get_viewport().frame_generation = frame_gen
		_dlss_presets(OS.get_cmdline_user_args())
	env.pathtracing_samples_per_pixel = spp
	env.pathtracing_debug_mode = pt_debug as Environment.PathtracingDebugMode
	env.pathtracing_max_bounces = 2
	if bamboo_shot:
		# The sun low ahead and to the right (the view looks toward +x, +z on its right): the greens lit from the
		# side, a bright horizon under a dark sky.
		sun_yaw = 65.0 # Turned to the view once the eye is placed (below).
		sun_elev = 17.0 if not sun_elev_set else sun_elev
		# The storm sky: the engine's weather sky, heavy cover, at its own settings as in play. Its reprojection draws
		# each pixel every 16th frame, so the shot's 20 frames fill it (drawn whole each frame at 128 steps it cost 16
		# times the sky's pixels and twice its steps: 350 ms a frame on the PC, issue 435).
		var ws := WeatherSkyMaterial.new()
		ws.set_shader_parameter("cloud_cover", 0.6)
		# --sky-params=name:value,...: the sky's shader parameters, for A/B cost checks (issue 435).
		for a in OS.get_cmdline_user_args():
			if a == "--sky-reprojection-half":
				ProjectSettings.set_setting("rendering/environment/sky/reprojection_resolution", 1)
			if a == "--sky-reprojection-block4":
				ProjectSettings.set_setting("rendering/environment/sky/reprojection_block", 0)
			if a == "--sky-reprojection-block8":
				ProjectSettings.set_setting("rendering/environment/sky/reprojection_block", 1)
			if a == "--sky-reprojection-settled":
				ProjectSettings.set_setting("rendering/environment/sky/reprojection_block", 2)
			if a.begins_with("--sky-params="):
				for pair in a.substr(13).split(","):
					var nv := pair.split(":")
					if nv[0] == "cloud_merged_march": # the material's own property
						ws.set(nv[0], bool(float(nv[1])))
					else:
						ws.set_shader_parameter(nv[0], float(nv[1]))
		sky.sky_material = ws
		_shot_sky = ws
		# Haze over the meadow: distance fog, light enough that the far groves show through it as the clip's tree
		# mass does. Godot's height fog takes 1 - exp((y - fog_height) * height_density) below fog_height whatever
		# the distance, so it sits just under the eye's ground (set again once the eye is placed): only the lower
		# ground off in the distance takes it, never the sward round the eye.
		env.fog_enabled = true
		env.fog_light_color = Color(0.68, 0.76, 0.78)
		env.fog_density = 0.0015
		env.fog_height = height(0, 0) - 0.2
		env.fog_height_density = 0.3
		env.fog_sky_affect = 0.0
		env.fog_sun_scatter = 0.15
		# The haze scatters the sky's own light into the view (aerial perspective, the sky radiance behind the haze),
		# not a fixed bright colour: with fog_light_color alone the groves 30 to 70 m off came out as bright as the sky
		# behind them (1.1 of it), where the clip's far trees are about half (0.52); without the fog 0.51.
		# GRASS_DIAG=fixedfog keeps the fixed colour.
		if not OS.get_environment("GRASS_DIAG").contains("fixedfog"):
			env.fog_aerial_perspective = 1.0
		if OS.get_environment("GRASS_DIAG").contains("nofog"):
			env.fog_enabled = false
		# The grade: the reference clip's own colour, by statistics transfer (Reinhard, Ashikhmin, Gooch and Shirley
		# 2001, "Color Transfer between Images", IEEE CG&A 21(5)): each channel of the shot's l-alpha-beta (log LMS,
		# decorrelated) moved to the clip's mean and standard deviation. The light underneath stays physical; this is
		# the camera's grade only, and also carries the clip's exposure (the l channel is log luminance). Two swatches
		# (sky and foliage), as the paper's section 4 (constants by _reference_grade()).
		# GRASS_DIAG=nograde renders without it, to measure the shot's own statistics (grade_stats.py prints both).
		if not OS.get_environment("GRASS_DIAG").contains("nograde"):
			env.adjustment_enabled = true
			env.adjustment_color_correction = _reference_grade()
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)
	var sun := DirectionalLight3D.new()
	sun_node = sun
	sun.rotation_degrees = Vector3(-sun_elev, sun_yaw, 0)
	sun.light_energy = sun_energy
	sun.shadow_enabled = not OS.get_environment("GRASS_DIAG").contains("noshadow")
	if shadow_max > 0.0:
		sun.directional_shadow_max_distance = shadow_max
	if OS.get_environment("GRASS_DIAG").contains("ssaa"):
		get_viewport().scaling_3d_mode = Viewport.SCALING_3D_MODE_BILINEAR
		get_viewport().scaling_3d_scale = 2.0
	# Raster stills run with SSAO, as the game's raster tier does (SSAO and SSR are raster only); nossao: without it.
	# fsr2: FSR 2 from half scale, so moving plants draw in the motion pass as with any upscaler (the visible-record
	# filter's lavapipe check, gpu-driven-plants.md 5j).
	env.ssao_enabled = raster and not OS.get_environment("GRASS_DIAG").contains("nossao")
	if OS.get_environment("GRASS_SSAO") != "":
		# GRASS_SSAO=intensity,power: the AO's strength and curve (Environment defaults 2 and 1.5; 1,1 is the plain
		# visibility a visibility-bitmask scan measures, BERLENGA_SSAO_BITMASK=1).
		var sp := OS.get_environment("GRASS_SSAO").split(",")
		env.ssao_intensity = float(sp[0])
		env.ssao_power = float(sp[1]) if sp.size() > 1 else 1.0
	if OS.get_environment("GRASS_DIAG").contains("fsr2"):
		get_viewport().scaling_3d_mode = Viewport.SCALING_3D_MODE_FSR2
		get_viewport().scaling_3d_scale = 0.5
	_raster_scaling = get_viewport().scaling_3d_mode
	_raster_scale = get_viewport().scaling_3d_scale
	_pt_scaling()
	if OS.get_environment("GRASS_DIAG").contains("nounder"):
		_hide_under.call_deferred()
	if OS.get_environment("GRASS_DIAG").contains("nograss"):
		_hide_grass.call_deferred()
	if OS.get_environment("GRASS_DIAG").contains("nocover"):
		_hide_cover.call_deferred() # Raster cost split (4 Dec): every VegetationField3D (herbs, groves, near plants) hidden.
	if OS.get_environment("GRASS_DIAG").contains("notrample"):
		_no_trample.call_deferred()
	if OS.get_environment("GRASS_DIAG").contains("novf"):
		_no_view_facing.call_deferred()
	if OS.get_environment("GRASS_DIAG").contains("nosun"):
		sun.light_energy = 0.0
	if OS.get_environment("GRASS_DIAG").contains("bounce0"):
		env.pathtracing_max_bounces = 0
	add_child(sun)
	if bamboo_shot and weather:
		# The deck's shadow on the land (WeatherMap3D.sun_light: the sun's projector): the reference's sun is behind
		# the cloud, the sward round the eye under its shadow, lit by the sky alone. Without it the sun lit the meadow
		# through the deck.
		for wn in get_children():
			if wn is WeatherMap3D:
				wn.sun_light = wn.get_path_to(sun)
	# Movers: a ball (radius from its SphereShape3D) and a walker (radius from its meta).
	ball = StaticBody3D.new()
	var bcs := CollisionShape3D.new()
	var bs := SphereShape3D.new()
	bs.radius = BALL_R
	bcs.shape = bs
	ball.add_child(bcs)
	var bm := MeshInstance3D.new()
	var sm := SphereMesh.new()
	sm.radius = BALL_R
	sm.height = BALL_R * 2.0
	var bmat := StandardMaterial3D.new()
	bmat.albedo_color = Color(0.7, 0.2, 0.15)
	sm.material = bmat
	bm.mesh = sm
	ball.add_child(bm)
	ball.add_to_group("grass_trample")
	ball.collision_layer = 2 # Not ground: the data map's height rays must not hit it.
	ball.position = Vector3(0, 50, 0)
	add_child(ball)
	walker = Node3D.new()
	walker.set_meta("trample_radius", 0.25)
	walker.add_to_group("grass_trample")
	walker.position = Vector3(0, 50, 0)
	var wm2 := MeshInstance3D.new()
	var cm := CapsuleMesh.new()
	cm.radius = 0.22
	cm.height = 1.7
	var cmat := StandardMaterial3D.new()
	cmat.albedo_color = Color(0.25, 0.27, 0.32)
	cm.material = cmat
	wm2.mesh = cm
	wm2.position.y = 0.85
	walker.add_child(wm2)
	add_child(walker)
	if test:
		grass.trample_recovery = 0.5

	cam = Camera3D.new()
	# GRASS_EYE=h: the eye h metres up instead of 1.7 (with --far-match: the sward seen more steeply).
	var eye_h := float(OS.get_environment("GRASS_EYE")) if OS.get_environment("GRASS_EYE") != "" else 1.7
	cam.position = Vector3(6, height(6, 20) + eye_h, 20)
	add_child(cam)
	cam.look_at(Vector3(0, -0.5 - 0.6 * (eye_h - 1.7), -8))
	if graze >= 0.0 and not far_view:
		cam.position = Vector3(6, height(6, 20) + 1.6, 20)
		cam.look_at(Vector3(4.5, height(4.5, 11.0), 11.0))
		# GRASS_LOOK=x,z,d,e: close on a point of the disc (a dung pat), from d metres back towards the eye, e up.
		var lk := OS.get_environment("GRASS_LOOK").split_floats(",")
		if lk.size() == 4:
			var at := Vector3(lk[0], height(lk[0], lk[1]), lk[1])
			var back := Vector2(6.0 - lk[0], 20.0 - lk[1]).normalized() * lk[2]
			cam.position = Vector3(lk[0] + back.x, height(lk[0] + back.x, lk[1] + back.y) + lk[3], lk[1] + back.y)
			cam.look_at(at)
	if flood.x >= 0.0:
		# The mark: the first point down the view's line under the flood's peak; seen from 3.5 m up the slope.
		var peak := -0.6 + flood.x
		var m := Vector2(6, 20)
		for i in 400:
			var q := Vector2(6, 20).lerp(Vector2(0, -8), i / 400.0)
			if height(q.x, q.y) < peak:
				m = q
				break
		var back := m + (Vector2(6, 20) - m).normalized() * 2.5 + Vector2(1.0, 0)
		cam.position = Vector3(back.x, height(back.x, back.y) + 1.6, back.y)
		cam.look_at(Vector3(m.x, peak - 0.1, m.y - 0.5))
	if crop_fields:
		cam.position = Vector3(0, height(0, 14) + 16.0, 14)
		cam.look_at(Vector3(0, height(0, -30), -30))
	if stubble_view:
		cam.position = Vector3(-6, height(-6, -71) + 1.7, -71)
		cam.look_at(Vector3(-10, height(-10, -80), -80))
	if crop_close:
		# Oats and rye stand taller: the eye above their heads.
		var eye := 1.1 if crop_name in ["wheat", "barley"] else (1.3 if crop_name == "oats" else 1.6)
		cam.position = Vector3(6, height(6, 20) + eye, 20)
		cam.look_at(Vector3(5.2, height(5.2, 17.6) + 0.75, 17.6))
		if crop_name == "oats":
			# At the field's edge, level with the panicles, the nearest half a metre off: they hang from
			# whorled branches against the sky.
			cam.position = Vector3(6, height(6, 19.75) + 0.95, 19.75)
			cam.look_at(Vector3(5.5, height(5.5, 18.0) + 1.0, 18.0))
	if (trample or close) and not test:
		# Closer, looking down on the trails.
		cam.position = Vector3(1.5, height(1.5, 17.0) + 1.6, 17.0)
		cam.look_at(Vector3(0.5, height(0.5, 10.0), 10.0))
	if ruts_view:
		ruts_ground = GroundSurface3D.new()
		ruts_ground.name = "Ruts"
		cam.name = "Eye"
		ruts_ground.follow_target = NodePath("../" + str(cam.name))
		ruts_ground.ground_type = GroundSurface3D.GROUND_SOIL
		ruts_ground.moisture = 0.7
		ruts_ground.keep_ruts = ruts_aged > 0.0
		ruts_ground.ruts_path = "user://grass_bench_ruts"
		if ruts_aged > 0.0:
			ruts_ground.clear_saved_ruts()
		ruts_ground.wind_ripples = false
		ruts_ground.desiccation_cracks = false
		ruts_ground.world_puddles = false
		add_child(ruts_ground)
	if far_view and not test:
		# From a corner, a little up, across the whole map: near plants, thinning, ground beyond.
		cam.position = Vector3(42, height(42, 42) + (2.0 if dolly else 7.0), 42)
		cam.look_at(Vector3(-20, height(-20, -20) - 2.0, -20))
	if far_grass > 0:
		# Across the meadow to the horizon, from standing height.
		cam.position = Vector3(0, height(0, 280) + 1.7, 280)
		cam.look_at(Vector3(0, height(0, 0) + 1.0, 0))
		cam.far = 1200.0
	if swamp and not test:
		# Walk from the usual view towards the deepest water until the shore, stand back from it.
		var from := Vector2(6, 20)
		var to := Vector2(-17, -6)
		var shore := to
		for k in 200:
			var q := from.lerp(to, k / 200.0)
			if height(q.x, q.y) < -0.6:
				shore = q
				break
		var dir := (to - from).normalized()
		var eye := shore - dir * 9.0 + Vector2(dir.y, -dir.x) * 1.5
		cam.position = Vector3(eye.x, height(eye.x, eye.y) + 2.6, eye.y)
		cam.look_at(Vector3(shore.x + dir.x * 6.0, -0.6, shore.y + dir.y * 6.0))
	if fairy:
		# The meadow fairy ring nearest the default view (GrassField3D.fairy_rings), from 8 m off and 4.5 m up.
		var best := Vector2(6, 20)
		var bd := 1e9
		for z in range(-90, 91):
			for x in range(-90, 91):
				var b: Vector3 = GrassField3D.get_fairy_ring_at(Vector3(x, 0, z))
				var d := Vector2(x, z).distance_to(Vector2(6, 20))
				if b.x > 0.8 and d < bd and height(x, z) > -0.3:
					bd = d
					best = Vector2(x, z)
		var away := (Vector2(6, 20) - best).normalized() if bd > 0.5 else Vector2(0, 1)
		var eye := best + away * 8.0
		cam.position = Vector3(eye.x, height(eye.x, eye.y) + 4.5, eye.y)
		cam.look_at(Vector3(best.x - away.x * 3.0, height(best.x, best.y), best.y - away.y * 3.0))
		print("GRASS_FAIRY ring front at ", best)
	if steep:
		var eye := Vector2(-4.0, 2.0)
		cam.position = Vector3(eye.x, height(eye.x, eye.y) + 1.7, eye.y)
		cam.look_at(Vector3(6.0, height(6.0, 16.0), 16.0))
		if OS.get_environment("GRASS_TERRACETTES") == "0":
			grass.terracettes = false
			if turf:
				turf.terracettes = false
	if deer_bed:
		# The freshest deer bed near the default view (GrassField3D.deer_beds) over the next fortnight from the bench's
		# day (--day's, else 180; GRASS_DEER_DAY=D that day only), seen from 2.4 m off and 1.6 m up.
		var day0 := 180.0
		var days := 15
		if OS.get_environment("GRASS_DEER_DAY") != "":
			day0 = float(OS.get_environment("GRASS_DEER_DAY"))
			days = 1
		elif season_day > 0:
			day0 = float(season_day) + 0.5
		var best := Vector2(6, 20)
		var day := day0
		var score := -1e9
		for k in days:
			for zi in range(-80, 81):
				for xi in range(-80, 81):
					var x := 6.0 + xi * 0.5
					var z := 20.0 + zi * 0.5
					var b: Vector4 = GrassField3D.get_deer_bed_at(Vector3(x, 0, z), day0 + k)
					var sc := b.x * 100.0 - Vector2(x, z).distance_to(Vector2(6, 20)) - 2.0 * k
					if b.x > 0.6 and sc > score and height(x, z) > -0.3:
						score = sc
						best = Vector2(x, z)
						day = day0 + k
		# The bed's middle: the point of it most pressed, on a fine grid round the hit.
		var top := -1.0
		var mid := best
		for zi in range(-8, 9):
			for xi in range(-8, 9):
				var q := best + Vector2(xi, zi) * 0.1
				var pq: float = GrassField3D.get_deer_bed_at(Vector3(q.x, 0, q.y), day).x
				if pq > top:
					top = pq
					mid = q
		best = mid
		grass.deer_bed_day = day
		if turf:
			turf.deer_bed_day = day
		var away := (Vector2(6, 20) - best).normalized() if best.distance_to(Vector2(6, 20)) > 0.5 else Vector2(0, 1)
		var off_m := float(OS.get_environment("GRASS_DEER_OFF")) if OS.get_environment("GRASS_DEER_OFF") != "" else 2.4
		var eye := best + away * off_m
		cam.position = Vector3(eye.x, height(eye.x, eye.y) + 1.6, eye.y)
		cam.look_at(Vector3(best.x - away.x * 0.3, height(best.x, best.y), best.y - away.y * 0.3))
		print("GRASS_DEER_BED at ", best, " day ", day, " ", GrassField3D.get_deer_bed_at(Vector3(best.x, 0, best.y), day))
	_t("ready_done")
	_t_cache("after setup")
	if OS.get_environment("GRASS_HASH_SPECIES") == "1":
		print("GRASS_SPECIES_HASH ", _species_hash())

# A closed wood (no tree patches) and, with the mask, an irregular clearing about 22 m across:
# the trees read the mask's red channel, so they stay out where it is 0, and the meadow, the
# sward and the edge plants fill the light (their shade rules) without a mask of their own.
func _set_clearing() -> void:
	for sp in cover.biome.species:
		var ps := sp as PlantSpecies
		if ps.canopy_radius > 0.0 or deer_trees.has(ps):
			ps.patch_scale = 0.0
			ps.mask_channel = 0 if clearing == 1 else -1
			if clearing == 2:
				ps.density = 0.1
	if clearing != 1:
		return
	var res := 192
	var img := Image.create_empty(res, res, false, Image.FORMAT_RGBA8)
	for y in res:
		for x in res:
			var w := Vector2((x + 0.5) / res * SIZE - SIZE * 0.5, (y + 0.5) / res * SIZE - SIZE * 0.5) - CLEARING_C
			var a := atan2(w.y, w.x)
			var r := (24.0 if deer_wood >= 0.0 else 11.0) + 2.5 * sin(3.0 * a) + 1.5 * sin(5.0 * a + 1.0)
			var v := smoothstep(r - 1.5, r + 1.5, w.length())
			img.set_pixel(x, y, Color(v, v, v, 1.0))
	cover.density_mask = ImageTexture.create_from_image(img)
	cover.density_mask_rect = Rect2(-SIZE * 0.5, -SIZE * 0.5, SIZE, SIZE)

# Game trails between five places round the meadow (clear of the pond), published for every field; the eye on the
# busiest stretch, 1.6 m up, looking 12 m along it.
func _set_trails() -> void:
	var goals := PackedVector3Array([Vector3(-30, 0, 30), Vector3(25, 0, 32), Vector3(30, 0, -5), Vector3(-28, 0, -2), Vector3(4, 0, 40)])
	var trails: Array = VegetationField3D.make_game_trails(dm, Rect2(-SIZE * 0.5, -SIZE * 0.5, SIZE, SIZE), goals, {"seed": 2})
	var st: WorldStand = WorldContracts.get_stand()
	st.set_trails(trails)
	var best: Dictionary = {}
	var best_score := -1.0
	for t in trails:
		var pts: PackedVector3Array = t["points"]
		var score: float = t["passes"] * minf(pts.size(), 40)
		if pts.size() > 12 and score > best_score:
			best_score = score
			best = t
	print("GRASS_TRAILS %d pieces, busiest %.0f passes" % [trails.size(), best.get("passes", 0.0)])
	if best.is_empty():
		return
	var bp: PackedVector3Array = best["points"]
	var e := bp[2]
	var k := 2
	while k < bp.size() - 1 and Vector2(bp[k].x - e.x, bp[k].z - e.z).length() < 12.0:
		k += 1
	cam.position = Vector3(e.x, height(e.x, e.z) + 1.6, e.z)
	cam.look_at(Vector3(bp[k].x, height(bp[k].x, bp[k].z) + 0.2, bp[k].z))

# 40 m up beside the clearing, looking down across it to its far edge and the wood beyond.
func _frame_clearing() -> void:
	if deer_wood >= 0.0:
		# At eye height (1.6 m) in the clearing's near half, looking across it to the far edge: the trees' browse line
		# and the cropped sward between.
		# In the clearing's south half (trunks 48 m apart, the edge trees' crowns leaning in to leave about 30 m of open sky), clear of the rim's
		# crowns, looking over it to the north edge, tipped up for the sky.
		var e2 := CLEARING_C + Vector2(1.0, -6.0)
		var t2 := CLEARING_C + Vector2(-1.0, 20.0)
		cam.fov = 75.0
		cam.position = Vector3(e2.x, height(e2.x, e2.y) + 1.6, e2.y)
		cam.look_at(Vector3(t2.x, height(t2.x, t2.y) + 1.6 + 26.0 * tan(deg_to_rad(19.0)), t2.y))
		return
	# From above the pond side, steep and narrow, so the wood frames the clearing and neither
	# the pond nor the map's edge is in view.
	var eye := CLEARING_C + Vector2(0.0, -13.0)
	var at := CLEARING_C + Vector2(0.0, 3.0)
	cam.fov = 50.0
	cam.position = Vector3(eye.x, height(eye.x, eye.y) + 40.0, eye.y)
	cam.look_at(Vector3(at.x, height(at.x, at.y), at.y))

# An undergrowth stand in the open meadow (--undergrowth): the most compact stand near the usual
# view with tall grass all round it, seen across it in side light from 5 m and 3 m up (at eye height the fronds are
# seen edge-on and sink into the grass).
func _frame_undergrowth() -> void:
	var usp: PlantSpecies = ug_field.biome.species[0]
	var tall: PlantSpecies = grass.rules
	var best := Vector3()
	var best_score := -1.0
	for gz in range(-20, 21):
		for gx in range(-20, 21):
			var c := Vector3(gx * 2.0, 0, gz * 2.0)
			if usp.get_patch_weight(c) < 0.99 or dm.get_water_depth_at(c) > 0.0:
				continue
			# Stand inside (radius 1.5 m), sward round it (a ring at 5 to 7 m), tall grass everywhere.
			var score := 0.0
			for k in 24:
				var a := k * TAU / 24.0
				var dir := Vector3(cos(a), 0, sin(a))
				var inner := c + dir * 1.5
				var ring := c + dir * (5.0 + (k % 3))
				score += usp.get_patch_weight(inner)
				score += 1.0 - usp.get_patch_weight(ring)
				if tall and tall.get_patch_weight(ring) < 0.99:
					score -= 2.0
				if dm.get_water_depth_at(ring) > 0.0:
					score -= 4.0
			if score > best_score:
				best_score = score
				best = c
	# Side light: look across the sun's heading.
	var sun_dir := -sun_node.global_transform.basis.z
	var side := Vector3(-sun_dir.z, 0, sun_dir.x).normalized()
	var eye := best + side * _env_f("UG_DIST", 5.0)
	cam.position = Vector3(eye.x, height(eye.x, eye.z) + _env_f("UG_EYE", 3.0), eye.z)
	cam.look_at(Vector3(best.x, height(best.x, best.z) + _env_f("UG_AT", 0.2), best.z))
	print("GRASS_UNDERGROWTH stand=%s score=%.1f eye=%s sward=%.2f" % [str(best), best_score, str(cam.position), ug_field.get_sward_shade_at(best)])
	if ug_edge:
		_frame_undergrowth_edge(best)

# The stand's edge, looked along: walk from the stand's centre towards the light side to where the
# patch ends, then stand 3.5 m along the edge at 1 m eye height, looking back along it, so the
# fronds' drop towards the grass shows against what is behind.
func _frame_undergrowth_edge(c: Vector3) -> void:
	var usp: PlantSpecies = ug_field.biome.species[0]
	# The straightest long stretch of the stand's edge within 30 m: points where the depth crosses 0,
	# scored by how far the stand runs on (depth > 0.5 m, 1.5 m in) and the meadow stays open (depth
	# < 0, 1 m out) along it.
	var best_score := -1
	var e := c
	var out := Vector3(1, 0, 0)
	for gx in range(-30, 31):
		for gz in range(-30, 31):
			var p := c + Vector3(gx, 0, gz)
			var d0 := usp.get_patch_depth(p)
			if absf(d0) > 0.15:
				continue
			var h := 0.3
			var g := Vector3(usp.get_patch_depth(p + Vector3(h, 0, 0)) - usp.get_patch_depth(p - Vector3(h, 0, 0)), 0, usp.get_patch_depth(p + Vector3(0, 0, h)) - usp.get_patch_depth(p - Vector3(0, 0, h)))
			if g.length() < 1e-6:
				continue
			var o := (-g).normalized()
			for sgn: float in [-1.0, 1.0]:
				var al: Vector3 = Vector3(-o.z, 0, o.x) * sgn
				var score := 0
				for t in range(0, 14):
					var q: Vector3 = p + al * float(t)
					if usp.get_patch_depth(q - o * 1.5) > 0.5 and usp.get_patch_depth(q + o * 1.0) < 0.0:
						score += 1
					else:
						break
				# The meadow to the right of the view: out must be the view's right.
				var view := al
				if Vector3(-view.z, 0, view.x).dot(o) < 0.0:
					continue
				if score > best_score:
					best_score = score
					e = p
					out = o
					ug_dir = al
	# Stand 1.5 m out from the edge, a step back along it, 1 m up, looking along the edge.
	var eye := e + out * 1.5 - ug_dir * 1.0
	cam.position = Vector3(eye.x, height(eye.x, eye.z) + 1.0, eye.z)
	var at := e + ug_dir * 7.0 - out * 1.2
	cam.look_at(Vector3(at.x, height(at.x, at.z) + 0.5, at.z))
	print("GRASS_UNDERGROWTH_EDGE edge=%s out=%s run=%d m eye=%s" % [str(e), str(out), best_score, str(cam.position)])

# --mushrooms[=preset index]: the group of mushrooms nearest the view (of that preset), from 0.9 m at
# 0.35 m up, the sun behind; the stand-in trunks only cast their shadows. Prints each species' count.
# --mounds: the nearest mound to the eye (an ant hill, a wood ant nest), seen from 1.6 m about 5 m off down-sun, so
# its group and the molehills round it are in the frame.
func _frame_mounds() -> void:
	var best := Vector3()
	var best_d := 1e9
	for si in cover.biome.species.size():
		var sp: PlantSpecies = cover.biome.species[si]
		if not sp.has_meta("sward_mound"):
			continue
		var pl := cover.get_placements(si)
		print("GRASS_MOUNDS species %d (%s) count %d" % [si, str(sp.get_meta("plant_preset", -1)), pl.size()])
		if float(sp.get_meta("sward_mound")) < 0.3:
			continue # Frame the ant hills and nests; the molehills come with them.
		for q in pl:
			var d := Vector2(q.x - cam.global_position.x, q.z - cam.global_position.z).length()
			if d < best_d:
				best_d = d
				best = q
	if best_d > 1e8:
		print("GRASS_MOUNDS none placed")
		return
	var f := -sun_node.global_transform.basis.z
	f.y = 0.0
	f = f.normalized()
	var eye := best - f * 5.0
	cam.position = Vector3(eye.x, height(eye.x, eye.z) + 1.6, eye.z)
	cam.look_at(best + Vector3(0, 0.1, 0))

func _frame_mushrooms() -> void:
	var best := Vector3()
	var best_d := 1e9
	for si in cover.biome.species.size():
		var sp: PlantSpecies = cover.biome.species[si]
		if not sp.has_meta("mushroom"):
			continue
		var pl := cover.get_placements(si)
		var gen_preset := -1
		print("GRASS_MUSHROOMS species %d count %d density %.3f" % [si, pl.size(), sp.density])
		if mushroom_view != "any" and str(si) != mushroom_view:
			continue
		for q in pl:
			var d := Vector2(q.x - cam.global_position.x, q.z - cam.global_position.z).length()
			if d < best_d:
				best_d = d
				best = q
	if best_d > 1e8:
		print("GRASS_MUSHROOMS none placed")
		return
	var f := -sun_node.global_transform.basis.z
	f.y = 0.0
	f = f.normalized()
	var eye := best - f * 0.9
	cam.position = Vector3(eye.x, height(eye.x, eye.z) + 0.35, eye.z)
	cam.look_at(best + Vector3(0, 0.06, 0))
	for ch in cover.get_children(true):
		if ch is MultiMeshInstance3D and ch.multimesh and ch.multimesh.mesh and ch.multimesh.mesh.get_aabb().size.y > 4.0:
			ch.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_SHADOWS_ONLY
	print("GRASS_MUSHROOMS view at %s" % str(best))

# Boulders for --rocks: lumpy weathered rocks, a little sunk, in front of the camera. Each is a disc
# on the ground for the fields' obstacles, its radius where the rock meets the soil.
func _place_rocks() -> void:
	var rng := RandomNumberGenerator.new()
	rng.seed = 23
	var fwd := -cam.global_transform.basis.z
	fwd.y = 0.0
	fwd = fwd.normalized()
	var right := Vector3(-fwd.z, 0, fwd.x)
	var list := PackedVector4Array()
	var mat := StandardMaterial3D.new()
	mat.albedo_color = Color(0.42, 0.40, 0.37)
	mat.roughness = 0.9
	# Weathered granite: lichen-mottled albedo and a fine grain normal map, triplanar.
	var grain := FastNoiseLite.new()
	grain.frequency = 0.02
	grain.fractal_octaves = 5
	var ramp := Gradient.new()
	ramp.set_color(0, Color(0.30, 0.29, 0.27))
	ramp.set_color(1, Color(0.62, 0.61, 0.56))
	ramp.add_point(0.55, Color(0.45, 0.44, 0.40))
	ramp.add_point(0.8, Color(0.50, 0.52, 0.44))
	var alb := NoiseTexture2D.new()
	alb.noise = grain
	alb.color_ramp = ramp
	alb.seamless = true
	mat.albedo_color = Color(1, 1, 1)
	mat.albedo_texture = alb
	var nrm := NoiseTexture2D.new()
	nrm.noise = grain
	nrm.as_normal_map = true
	nrm.bump_strength = 6.0
	nrm.seamless = true
	mat.normal_enabled = true
	mat.normal_texture = nrm
	mat.uv1_triplanar = true
	mat.uv1_world_triplanar = true
	mat.uv1_scale = Vector3(0.6, 0.6, 0.6)
	var lumps := FastNoiseLite.new()
	lumps.frequency = 1.1
	lumps.fractal_octaves = 3
	for k in rocks:
		var d := rng.randf_range(1.5, 5.0) if forest else rng.randf_range(3.0, 10.0)
		var q := cam.global_position + fwd * d + right * rng.randf_range(-0.45, 0.45) * d
		var r := rng.randf_range(0.3, 1.0)
		if forest and k == 0:
			d = 2.6 # The one in the middle of the frame.
			q = cam.global_position + fwd * d
			r = 0.75
		var y := height(q.x, q.z)
		# A unit sphere made lumpy by noise (+-15%): rounded, weathered, no two alike.
		var sm := SphereMesh.new()
		sm.radius = 1.0
		sm.height = 2.0
		sm.radial_segments = 48
		sm.rings = 24
		var arr := sm.get_mesh_arrays()
		var verts: PackedVector3Array = arr[Mesh.ARRAY_VERTEX]
		lumps.seed = 100 + k
		var widest := 0.0
		for i in verts.size():
			var v := verts[i]
			verts[i] = v * (1.0 + 0.15 * lumps.get_noise_3dv(v))
			widest = maxf(widest, Vector2(verts[i].x, verts[i].z).length())
		arr[Mesh.ARRAY_VERTEX] = verts
		arr[Mesh.ARRAY_NORMAL] = null
		arr[Mesh.ARRAY_TANGENT] = null
		var stl := SurfaceTool.new()
		stl.create_from_arrays(arr)
		stl.deindex()
		stl.generate_normals()
		stl.generate_tangents()
		stl.set_material(mat)
		var mi := MeshInstance3D.new()
		mi.mesh = stl.commit()
		# Semi-axes r, 0.55 r, r; centre 0.15 r up: the rock meets the ground at 0.96 r.
		mi.transform = Transform3D(Basis(Vector3.UP, rng.randf() * TAU).scaled(Vector3(r, 0.55 * r, r)), Vector3(q.x, y + 0.15 * r, q.z))
		add_child(mi)
		# Its keep-out: the widest the lumpy rock gets, so no stem stands under its bulge.
		list.append(Vector4(q.x, y, q.z, widest * r))
	if not rocks_through:
		for f in [grass, under, turf, cover, ug_field]:
			if f:
				f.obstacles = list
	if no_rock_foot and cover:
		for sp in cover.biome.species:
			sp.rock_foot = 0.0
	print("GRASS_ROCKS %d through=%s" % [list.size(), str(rocks_through)])

func _env_f(k: String, d: float) -> float:
	return float(OS.get_environment(k)) if OS.get_environment(k) != "" else d

# Stand at a wood's edge: the tree nearest the usual view, seen from the open side.
func _frame_forest() -> void:
	var trees := cover.get_placements(0)
	if trees.is_empty():
		return
	# The edge tree with the most edge plants (bramble, bracken, foxglove) around it, near the view.
	var edge: Array = []
	for k in [1, 2, 3]:
		edge.append_array(cover.get_placements(k))
	var best: Vector3 = trees[0]
	var best_score := -1.0
	for t in trees:
		if Vector2(t.x - 1.5, t.z - 17.0).length() > 35.0:
			continue
		var score := 0.0
		for e in edge:
			if Vector2(e.x - t.x, e.z - t.z).length() < 7.0:
				score += 1.0
		if score > best_score:
			best_score = score
			best = t
	# Darkest side: away from the other trees.
	var away := Vector3()
	for t in trees:
		var d := Vector3(best.x - t.x, 0, best.z - t.z)
		if d.length() > 0.1 and d.length() < 15.0:
			away += d.normalized() / d.length()
	away = away.normalized() if away.length() > 1e-3 else Vector3(0, 0, 1)
	var eye := best + away * 7.0
	var at := best - away * 3.0
	if forest_in:
		# Between trunks: the point inside the wood farthest from any of them.
		var side := Vector3(-away.z, 0, away.x)
		var far_d := 0.0
		for k in 24:
			var cand := best - away * (2.0 + (k % 6)) + side * (float(k / 6) * 1.5 - 2.25)
			var near_d := 1e9
			for t in trees:
				near_d = min(near_d, Vector2(t.x - cand.x, t.z - cand.z).length())
			if near_d > far_d:
				far_d = near_d
				eye = cand
		at = eye - away * 6.0
	if far_view:
		# Back out into the open: the edge's bracken and bramble 30 to 60 m off.
		eye = best + away * 38.0
		at = best
	cam.position = Vector3(eye.x, height(eye.x, eye.z) + (2.5 if far_view else 1.5), eye.z)
	cam.look_at(Vector3(at.x, height(at.x, at.z) + (-0.4 if forest_in else 0.3), at.z))
	print("GRASS_FOREST tree=%s eye=%s shade_under=%.2f" % [str(best), str(cam.position), cover.get_shade_at(best)])

# Ground plants from PlantGenerator (three variants each), in patches (PlantSpecies.patch_*),
# drawn near only: wildflower drifts, plantain, clover between the tall grass, sedge by the water.
# --prims: triangles drawn in the frame, then again without each group of plants, to show
# where the triangles go (which plants would gain from cheaper far forms).
func _print_prims() -> void:
	var info := func(): return RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_TOTAL_PRIMITIVES_IN_FRAME)
	print("PRIMS total=%d" % info.call())
	var imp_cells := 0
	for node in find_children("*", "MultiMeshInstance3D", true, false):
		if node.multimesh and node.multimesh.mesh and node.multimesh.mesh.has_meta("impostor_of"):
			imp_cells += 1
	print("PRIMS cells drawing impostors: %d" % imp_cells)
	if not raster:
		return # Path traced frames are too slow to repeat per group.
	var groups := {}
	for node in find_children("*", "MultiMeshInstance3D", true, false):
		var mmi := node as MultiMeshInstance3D
		if mmi.multimesh and mmi.multimesh.mesh:
			var m := mmi.multimesh.mesh
			var key: String = str(m.get_meta("preset")) if m.has_meta("preset") else (m.resource_name if m.resource_name != "" else _mesh_key(mmi))
			if not groups.has(key):
				groups[key] = []
			groups[key].append(mmi)
	for key in groups:
		for mmi in groups[key]: mmi.visible = false
		for i in 3: await RenderingServer.frame_post_draw
		print("PRIMS without %s (%d nodes): %d" % [key, groups[key].size(), info.call()])
		for mmi in groups[key]: mmi.visible = true
		var cam := get_viewport().get_camera_3d().global_position
		for far_d in [10.0, 20.0, 40.0]:
			var hidden := 0
			for mmi in groups[key]:
				var bb: AABB = mmi.global_transform * mmi.get_aabb()
				if bb.get_center().distance_to(cam) > far_d:
					mmi.visible = false; hidden += 1
			for i in 3: await RenderingServer.frame_post_draw
			print("PRIMS   %s beyond %d m (%d nodes): %d" % [key, far_d, hidden, info.call()])
			for mmi in groups[key]: mmi.visible = true
	for i in 3: await RenderingServer.frame_post_draw

func _mesh_key(mmi: MultiMeshInstance3D) -> String:
	var m := mmi.multimesh.mesh
	if not (mmi.get_parent() is VegetationField3D):
		return mmi.get_parent().get_class()
	var tris := 0
	for i in m.get_surface_count():
		var a := m.surface_get_arrays(i)
		tris += (a[Mesh.ARRAY_INDEX].size() if a[Mesh.ARRAY_INDEX] else a[Mesh.ARRAY_VERTEX].size()) / 3
	return "plant %.1fm %d surf %dk tris" % [m.get_aabb().size.y, m.get_surface_count(), tris / 1000]

func _variants(preset: int, count: int, size := 1.0) -> Array:
	var gen := PlantGenerator.new()
	gen.textures = not notex
	gen.preset = preset
	gen.size = size
	gen.apply_preset_colors()
	gen.season = bench_season
	var meshes := gen.generate_variants(count)
	for m in meshes:
		m.set_meta("preset", preset)
	return meshes

# Far away the ground takes each plant's colour (PlantSpecies.far_color, as make_floor() sets it):
# its leaves a little darker, hiding more ground the taller it is. Litter and twigs are the
# ground's own already.
func _set_far_colors(b: Biome) -> void:
	for sp in b.species:
		var spc := sp as PlantSpecies
		if spc.meshes.is_empty() or spc.visibility_range <= 0.0 or spc.far_color.a > 0.0:
			continue
		var m: Mesh = spc.meshes[0]
		if not m.has_meta("preset"):
			continue
		var preset: int = m.get_meta("preset")
		if preset in [PlantGenerator.PRESET_LEAF_LITTER, PlantGenerator.PRESET_NEEDLE_LITTER, PlantGenerator.PRESET_TWIGS]:
			continue
		var gen := PlantGenerator.new()
		gen.preset = preset
		gen.apply_preset_colors()
		var lc: Color = gen.leaf_color * 0.8
		if preset in [PlantGenerator.PRESET_KNAPWEED, PlantGenerator.PRESET_SCABIOUS, PlantGenerator.PRESET_WILD_CARROT, PlantGenerator.PRESET_SORREL]:
			lc = lc.lerp(gen.petal_color, 0.35) # Tall flowers: their colour shows from afar.
		spc.far_color = Color(lc.r, lc.g, lc.b, clampf(m.get_aabb().end.y / 0.6, 0.2, 0.9))

func _cover_biome() -> Biome:
	if OS.get_environment("GRASS_FAR_HEATH") == "1":
		# GRASS_FAR_HEATH=1: dry heath (make_heath: heather, gorse, broom) instead of the meadow's herbs, for the far
		# shell's clumps and gaps.
		var hb := Biome.new()
		var hs: Array[PlantSpecies] = []
		hs.assign(PlantGenerator.make_heath(PlantGenerator.HEATH_DRY, 3, true))
		hb.species = hs
		return hb
	var flowers := PlantSpecies.new()
	flowers.meshes = _variants(PlantGenerator.PRESET_DAISY, 3) + _variants(PlantGenerator.PRESET_BUTTERCUP, 3) + _variants(PlantGenerator.PRESET_DANDELION, 3)
	flowers.spacing = 0.25
	flowers.footprint = 0.12
	flowers.density = 0.9
	flowers.scale_range = Vector2(1.1, 1.5)
	flowers.patch_scale = 6.0
	flowers.patch_cover = 0.35
	flowers.patch_seed = 11
	flowers.visibility_range = 15.0
	var sedge := PlantSpecies.new()
	sedge.meshes = _variants(PlantGenerator.PRESET_SEDGE, 3)
	sedge.spacing = 0.45
	sedge.footprint = 0.2
	sedge.density = 0.8
	sedge.set_rule_range(PlantSpecies.RULE_WATER_DISTANCE, Vector2(0.0, 3.0))
	sedge.set_rule_fade(PlantSpecies.RULE_WATER_DISTANCE, 1.5)
	sedge.visibility_range = 30.0
	var plantain := PlantSpecies.new()
	plantain.meshes = _variants(PlantGenerator.PRESET_PLANTAIN, 3)
	plantain.spacing = 0.5
	plantain.footprint = 0.15
	plantain.density = 0.5
	plantain.patch_scale = 4.0
	plantain.patch_cover = 0.35
	plantain.patch_seed = 21
	plantain.visibility_range = 12.0
	# Clover where the tall grass is not: the complement of its patches.
	var clover := PlantSpecies.new()
	clover.meshes = _variants(PlantGenerator.PRESET_CLOVER, 3)
	clover.spacing = 0.22
	clover.footprint = 0.0
	clover.density = 0.8
	clover.scale_range = Vector2(0.8, 1.2)
	clover.patch_scale = TALL_PATCH
	clover.patch_cover = TALL_COVER
	clover.patch_seed = 5
	clover.patch_invert = true
	clover.visibility_range = 10.0
	# The rest of a real meadow (docs/ideas/plant-generator.md, "More species"): coarse grass
	# tussocks, weeds in patches, last year's dead grass under everything.
	var tussock := PlantSpecies.new()
	tussock.meshes = _variants(PlantGenerator.PRESET_COCKSFOOT, 3) + _variants(PlantGenerator.PRESET_TIMOTHY, 3)
	tussock.spacing = 0.7
	tussock.footprint = 0.2
	tussock.density = 0.45
	tussock.scale_range = Vector2(0.8, 1.15)
	tussock.patch_scale = TALL_PATCH
	tussock.patch_cover = TALL_COVER
	tussock.patch_seed = 5
	tussock.visibility_range = 25.0
	var nettle := PlantSpecies.new()
	nettle.meshes = _variants(PlantGenerator.PRESET_NETTLE, 3)
	nettle.spacing = 0.35
	nettle.footprint = 0.15
	nettle.density = 0.85
	nettle.patch_scale = 5.0
	nettle.patch_cover = 0.22
	nettle.patch_seed = 31
	nettle.set_rule_range(PlantSpecies.RULE_WATER_DISTANCE, Vector2(1.0, 25.0)) # Moist, rich ground.
	nettle.set_rule_fade(PlantSpecies.RULE_WATER_DISTANCE, 4.0)
	nettle.visibility_range = 25.0
	var dock := PlantSpecies.new()
	dock.meshes = _variants(PlantGenerator.PRESET_DOCK, 3)
	dock.spacing = 0.9
	dock.footprint = 0.25
	dock.density = 0.5
	dock.patch_scale = 7.0
	dock.patch_cover = 0.35
	dock.patch_seed = 41
	dock.visibility_range = 20.0
	var thistle := PlantSpecies.new()
	thistle.meshes = _variants(PlantGenerator.PRESET_THISTLE, 3)
	thistle.set_meta("plant_preset", PlantGenerator.PRESET_THISTLE) # SeedDown3D finds the heads by it
	thistle.spacing = 1.6
	thistle.footprint = 0.25
	thistle.density = 0.35
	thistle.visibility_range = 20.0
	var yarrow := PlantSpecies.new()
	yarrow.meshes = _variants(PlantGenerator.PRESET_YARROW, 3)
	yarrow.spacing = 0.5
	yarrow.footprint = 0.1
	yarrow.density = 0.6
	yarrow.patch_scale = 5.0
	yarrow.patch_cover = 0.3
	yarrow.patch_seed = 51
	yarrow.set_rule_range(PlantSpecies.RULE_WATER_DISTANCE, Vector2(6.0, 1000000.0)) # Drier ground.
	yarrow.set_rule_fade(PlantSpecies.RULE_WATER_DISTANCE, 3.0)
	yarrow.visibility_range = 15.0
	var dry := PlantSpecies.new()
	dry.meshes = _variants(PlantGenerator.PRESET_DRY_GRASS, 3)
	dry.spacing = 0.3
	dry.footprint = 0.0
	dry.density = 0.55
	dry.scale_range = Vector2(0.7, 1.2)
	dry.visibility_range = 12.0
	# Tall meadow flowers (plant-generator.md): knapweed and sorrel through the meadow, scabious and
	# wild carrot on the drier ground; they stand clear of the grass and read from further away.
	var tall := PlantSpecies.new()
	tall.meshes = _variants(PlantGenerator.PRESET_KNAPWEED, 3) + _variants(PlantGenerator.PRESET_SORREL, 3)
	tall.spacing = 0.35
	tall.footprint = 0.08
	tall.density = 0.8
	tall.scale_range = Vector2(1.1, 1.4)
	tall.patch_scale = 7.0
	tall.patch_cover = 0.5
	tall.patch_seed = 61
	tall.visibility_range = 30.0
	var tall_dry := PlantSpecies.new()
	tall_dry.meshes = _variants(PlantGenerator.PRESET_SCABIOUS, 3) + _variants(PlantGenerator.PRESET_WILD_CARROT, 3)
	tall_dry.spacing = 0.4
	tall_dry.footprint = 0.08
	tall_dry.density = 0.75
	tall_dry.scale_range = Vector2(1.1, 1.4)
	tall_dry.patch_scale = 8.0
	tall_dry.patch_cover = 0.35
	tall_dry.patch_seed = 67
	tall_dry.set_rule_range(PlantSpecies.RULE_WATER_DISTANCE, Vector2(8.0, 1000000.0))
	tall_dry.set_rule_fade(PlantSpecies.RULE_WATER_DISTANCE, 4.0)
	tall_dry.visibility_range = 30.0
	var b := Biome.new()
	b.species = [flowers, sedge, plantain, clover, nettle, dock, thistle, tussock, yarrow, dry, tall, tall_dry]
	if OS.get_environment("GRASS_DIAG").contains("notall"):
		b.species = b.species.slice(0, 10)
	if fog:
		# Ahead of the bench's own tall grass, so the drifts claim their room first.
		b.species = b.species.slice(0, 10) + Array(PlantGenerator.make_flowering_grasses(3, not notex, bench_season)) + b.species.slice(10)
	if bamboo:
		# Bamboo groves first: the culms claim their ground before the meadow's plants.
		# The shot's crowns start about two thirds up the culm, as in the clip (Paulo, 3 Dec): one sd above the measured mean
		# (make_bamboo's crown_base). GRASS_DIAG=lowcrown keeps the measured height to crown base.
		var crown_base := 0.0 if (not bamboo_shot or OS.get_environment("GRASS_DIAG").contains("lowcrown")) else 0.68
		var bam: Array = PlantGenerator.make_bamboo(4, not notex, bench_season, 0.0 if no_impostors else 45.0, crown_base)
		(bam[0] as PlantSpecies).patch_cover = 0.2 # A few groves in the meadow, not a bamboo forest (cloud renders).
		if bamboo_shot:
			# The reference clip's meadow: groves all round it, one long arching sward and low herbs under it, no tall
			# flowers standing out of it.
			(bam[0] as PlantSpecies).patch_cover = 0.45
			# The sward's plants by how often a survey finds them (SpeciesMix): grassland dominated by cogon grass, the
			# shot's sward, on 112 stands in Hyogo (Ishida, Ema and Kuroda 2022, Vegetation Science 39:93, Table 2,
			# type A1): silver grass and mugwort V; horsetail and loosestrife IV; cinquefoil, paspalum, yellow sorrel,
			# violets, goldenrod and bush clover III; plantain r. Each on its own patches (cogon grass, the sward
			# itself, is the blade field). Clumps 4 m: the survey's stands are not sized in it (drawn).
			var silver := PlantSpecies.new()
			silver.meshes = _variants(PlantGenerator.PRESET_SILVER_GRASS, 3)
			# A clump of 29 to 43 tillers (Front. Plant Sci. 7:802) where a stand holds about 40 tillers a square metre
			# (natural Miscanthus stands, measured for M. sacchariflorus x lutarioriparius, PMC9885154): a clump a metre.
			silver.spacing = 1.0
			silver.footprint = 0.3
			silver.density = 0.9
			# Kept short: these levee grasslands are mown several times a year and stand about 0.5 m tall (Ema et
			# al. 2021, cited by Ishida et al. 2022 p. 96), against more than 1 m for uncut silver-grass meadow
			# (Itow 1974). The clumps are built 1.1 to 2.4 m tall, so a third to two fifths: 0.4 to 0.9 m.
			silver.scale_range = Vector2(0.33, 0.4)
			silver.visibility_range = 60.0
			var violet := PlantSpecies.new()
			violet.meshes = _variants(PlantGenerator.PRESET_VIOLET, 3)
			violet.spacing = 0.3
			violet.footprint = 0.05
			violet.density = 0.7
			violet.visibility_range = 10.0
			# Mugwort, cut with the sward like the silver grass: 0.6 to 1.9 m stems (Flora of North America) at two
			# fifths, about 0.5 m. Ramets 30 to 55 a square metre (Barney et al. 2005), two to four a plant.
			var mugwort := PlantSpecies.new()
			mugwort.meshes = _variants(PlantGenerator.PRESET_MUGWORT, 3)
			mugwort.spacing = 0.3
			mugwort.footprint = 0.1
			mugwort.density = 0.9
			mugwort.scale_range = Vector2(0.37, 0.45)
			mugwort.visibility_range = 25.0
			# Field horsetail's green shoots, under the cut height already (15 to 60 cm). Fields hold 180 to 280
			# shoots a square metre (Pratt et al. 2024); a grassland less: about 90 here (one to three a plant at
			# 0.15 m, drawn), and only near the eye, where the thin whorls show.
			var horsetail := PlantSpecies.new()
			horsetail.meshes = _variants(PlantGenerator.PRESET_HORSETAIL, 3)
			horsetail.spacing = 0.15
			horsetail.footprint = 0.0
			horsetail.density = 0.9
			horsetail.visibility_range = 7.0
			# The survey's other herbs, sized from Flora of China (goldenrod: Jang, Yang and Oh 2012). The upright ones
			# cut to the sward's 0.5 m like the silver grass; spacings and densities not found (drawn).
			var herbs := []
			for h in [[PlantGenerator.PRESET_LOOSESTRIFE, 0.25, Vector2(1, 1), 12.0, "IV", "Lysimachia japonica"],
					[PlantGenerator.PRESET_CINQUEFOIL, 0.3, Vector2(1, 1), 12.0, "III", "Potentilla freyniana"],
					[PlantGenerator.PRESET_PASPALUM, 0.3, Vector2(0.5, 0.7), 25.0, "III", "Paspalum thunbergii"],
					[PlantGenerator.PRESET_YELLOW_SORREL, 0.3, Vector2(1, 1), 10.0, "III", "Oxalis corniculata"],
					[PlantGenerator.PRESET_GOLDENROD, 0.4, Vector2(0.45, 0.6), 25.0, "III", "Solidago virgaurea"],
					[PlantGenerator.PRESET_BUSH_CLOVER, 0.6, Vector2(1, 1), 12.0, "III", "Lespedeza pilosa"]]:
				var hs := PlantSpecies.new()
				hs.meshes = _variants(h[0], 3)
				hs.spacing = h[1]
				hs.footprint = 0.05
				hs.density = 0.8
				hs.scale_range = h[2]
				hs.visibility_range = h[3]
				herbs.append([hs, h[4], h[5]])
			# The upright plants that stand out of the sward near the eye, which the shot's framing looks for.
			silver.set_meta("near_upright", true)
			mugwort.set_meta("near_upright", true)
			for h in herbs:
				if h[0].scale_range.x < 1.0:
					h[0].set_meta("near_upright", true) # Paspalum and goldenrod, cut to the sward's height.
			var mix := SpeciesMix.new()
			mix.seed = 3100
			# Within the stand: each species' cover (%) in the twenty 1 m quadrats of a native semi-natural grassland
			# (Tsutsumi et al. 2022, PLOS ONE 17:e0275808, S2 Table, native pasture 2019). Most species stand thin in
			# nearly every quadrat and dense in a few: those clumps are what SpeciesMix.set_covers grows. Horsetail,
			# goldenrod, cinquefoil and plantain were not in its quadrats: they keep the constancy classes' patches.
			var quadrats := {
				"Miscanthus sinensis": [3, 30, 25, 0.5, 5, 0.5, 1, 0.5, 0.5, 0, 2, 0.5, 2, 8, 3, 1, 10, 0.5, 0.5, 1],
				"Artemisia indica": [0, 0, 5, 0, 1, 3, 0, 8, 0.5, 1, 2, 1, 2, 10, 3, 3, 1, 10, 0.5, 2],
				"Paspalum thunbergii": [2, 15, 5, 30, 25, 3, 10, 15, 2, 10, 5, 1, 1, 10, 5, 1, 30, 1, 5, 2],
				"Lysimachia japonica": [0.5, 0.5, 0.5, 0.5, 1, 0.5, 15, 2, 1, 0.5, 0.5, 0.5, 1, 0.5, 1, 0.5, 2, 0.5, 0.5, 0.5],
				"Oxalis corniculata": [1, 1, 0.5, 1, 0, 1, 0.5, 1, 15, 1, 0, 0.5, 3, 1, 4, 0.5, 2, 2, 1, 1],
				"Viola grypoceras": [0, 0, 5, 0.5, 25, 0, 1, 0.5, 0, 0.5, 0.5, 0, 0.5, 0.5, 2, 0.5, 1, 0.5, 0.5, 0],
				"Lespedeza pilosa": [0, 15, 0, 0, 0, 0, 0.5, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0.5, 15],
			}
			var nofit := OS.get_environment("GRASS_DIAG").contains("constancy") # The old constancy-only patches.
			var add := func(sp: PlantSpecies, cls: String, latin: String, src: String) -> void:
				var k := mix.add_species(sp, SpeciesMix.constancy_frequency(cls), 4.0, src)
				if quadrats.has(latin) and not nofit:
					mix.set_covers(k, PackedFloat32Array(quadrats[latin]))
					mix.set_source(k, src + "; cover: Tsutsumi et al. 2022, S2 Table")
			add.call(silver, "V", "Miscanthus sinensis", "Ishida et al. 2022, Veg. Sci. 39:93, Table 2 (A1)")
			add.call(mugwort, "V", "Artemisia indica", "Ishida et al. 2022 (Artemisia indica)")
			add.call(horsetail, "IV", "Equisetum arvense", "Ishida et al. 2022 (Equisetum arvense)")
			for h in herbs:
				add.call(h[0], h[1], h[2], "Ishida et al. 2022 (%s)" % h[2])
			add.call(violet, "III", "Viola grypoceras", "Ishida et al. 2022 (Viola grypoceras)")
			add.call(plantain, "r", "Plantago asiatica", "Ishida et al. 2022 (Plantago asiatica)")
			b.species = Array(mix.apply())
			if OS.get_environment("GRASS_DIAG").contains("evenmix"):
				# The slider's other side: the same shares spread evenly, no clumps (each at its share of its density).
				for k in mix.get_species_count():
					var esp: PlantSpecies = mix.get_species(k)
					if esp:
						if mix.get_covers(k).is_empty():
							esp.density *= mix.get_frequency(k)
						esp.patch_scale = 0.0
						esp.drift_scale = 0.0 # Measured-cover species: the same count (drifts only gather it), spread out.
			bamboo_mix = mix
		# The groves' lit edges: their shrub mantle (PlantGenerator.make_bamboo_edge), after the culms' patches are set.
		var edge: Array = PlantGenerator.make_bamboo_edge(bam[0], 3, not notex, bench_season)
		b.species = bam + edge + b.species
	if graze >= 0.0:
		# Deer grazing (PlantSpecies.RULE_BROWSE, as make_floor's sets): the tall grasses and palatable herbs go where
		# the pressure is high; rosettes (plantain, clover, sedge) and the unpalatable nettle, dock and thistle stay.
		for sp in [flowers, tussock, yarrow, dry, tall, tall_dry]:
			(sp as PlantSpecies).set_rule_range(PlantSpecies.RULE_BROWSE, Vector2(0.0, 0.45))
			(sp as PlantSpecies).set_rule_fade(PlantSpecies.RULE_BROWSE, 0.25)
	if graze >= 0.0 and OS.get_environment("GRASS_STOCK") != "":
		# GRASS_STOCK=cattle|horse|deer: the stock's dung and roughs (PlantGenerator.make_grazing) on the browse disc,
		# listed before the herbs so the herbs keep off them.
		var gset := {"cattle": PlantGenerator.GRAZE_CATTLE, "horse": PlantGenerator.GRAZE_HORSE, "deer": PlantGenerator.GRAZE_DEER}.get(OS.get_environment("GRASS_STOCK"), PlantGenerator.GRAZE_CATTLE) as int
		b.species = Array(PlantGenerator.make_grazing(gset, 3, not notex, bench_season)) + b.species
	if forest:
		for sp in b.species:
			(sp as PlantSpecies).set_rule_range(PlantSpecies.RULE_SHADE, Vector2(0.0, 0.4))
			(sp as PlantSpecies).set_rule_fade(PlantSpecies.RULE_SHADE, 0.2)
		# Bigger plants first: the edge shrubs and bracken claim their space before the herbs.
		var floor_sp := _stand_floor()
		b.species = _stand_trees() + floor_sp.slice(0, 3) + b.species + floor_sp.slice(3)
	if mounds_view != "":
		# Ant hills and molehills (or wood ant nests): listed first, so the herbs make room round them.
		# In the wood, after the trees: the nests read the crowns' shade, needle share and edge.
		var k := 0
		while k < b.species.size() and (b.species[k] as PlantSpecies).canopy_radius > 0.0:
			k += 1
		var ms := Array(PlantGenerator.make_mounds(PlantGenerator.MOUNDS_WOOD if mounds_view == "wood" else PlantGenerator.MOUNDS_MEADOW, 3, not notex))
		b.species = b.species.slice(0, k) + ms + b.species.slice(k)
	if swamp or river_plants:
		wet_sp = _wetland_species()
		b.species = wet_sp + b.species
	if no_far:
		for sp in b.species:
			(sp as PlantSpecies).far_color = Color(0, 0, 0, 0)
	else:
		_set_far_colors(b)
	# Worn paths: each plant resists trampling by its growth form (PlantGenerator presets; make_*
	# species are tagged already, the bench's own are not).
	for sp in b.species:
		var ps := sp as PlantSpecies
		if ps.trample_resistance <= 0.0 and not ps.meshes.is_empty() and ps.meshes[0].has_meta("preset"):
			ps.trample_resistance = PlantGenerator.get_trample_resistance(ps.meshes[0].get_meta("preset"))
	return b

# Hydrosere zonation (Spence 1982; Keddy 2010): floating-leaved plants in deeper water,
# bulrush and reed in the shallows and a few metres onto wet land, soft rush on the
# wet shore. Water depth and distance come from the TerrainDataMap3D.
# Standing at the shore of the bench pond, as a person would, from a rise behind it.
func _wetland_species() -> Array:
	var lily := PlantSpecies.new()
	lily.meshes = _variants(PlantGenerator.PRESET_WATER_LILY, 3)
	lily.floating = true
	lily.spacing = 1.1
	lily.footprint = 0.5
	lily.density = 0.9
	lily.patch_scale = 6.0
	lily.patch_cover = 0.7
	lily.patch_seed = 81
	lily.set_rule_range(PlantSpecies.RULE_WATER_DEPTH, Vector2(0.35, 2.5))
	lily.set_rule_fade(PlantSpecies.RULE_WATER_DEPTH, 0.2)
	lily.visibility_range = 50.0
	if OS.get_environment("GRASS_FLOW") != "0" and "water_flow_range" in lily:
		# Rooted water plants thin as the current rises over 0.01 to 1 m/s and are rare above it (Chambers et al.
		# 1991, Bow River): still water and a river's slow margins only.
		lily.set_rule_range(PlantSpecies.RULE_WATER_FLOW, Vector2(0.0, 0.01))
		lily.set_rule_fade(PlantSpecies.RULE_WATER_FLOW, 0.99)
	var cattail := PlantSpecies.new()
	cattail.meshes = _variants(PlantGenerator.PRESET_CATTAIL, 3)
	cattail.spacing = 0.7
	cattail.footprint = 0.35
	cattail.density = 0.9
	cattail.patch_scale = 5.0
	cattail.patch_cover = 0.5
	cattail.patch_seed = 83
	cattail.set_rule_range(PlantSpecies.RULE_WATER_DEPTH, Vector2(0.1, 0.5))
	cattail.set_rule_fade(PlantSpecies.RULE_WATER_DEPTH, 0.05)
	cattail.visibility_range = 60.0
	if lily.has_method("uses_water_flow") or "water_flow_range" in lily:
		cattail.set("water_flow_range", lily.get("water_flow_range"))
		cattail.set("water_flow_fade", lily.get("water_flow_fade"))
	var reed := PlantSpecies.new()
	reed.meshes = _variants(PlantGenerator.PRESET_REED, 3)
	reed.spacing = 0.6
	reed.footprint = 0.3
	reed.density = 0.95
	reed.patch_scale = 8.0
	reed.patch_cover = 0.6
	reed.patch_seed = 85
	# The bench pond is only 0.75 m deep: the bands are squeezed (reed to 0.45 m, not 1 to 2 m)
	# so every zone shows; the note lists the real depths.
	reed.set_rule_range(PlantSpecies.RULE_WATER_DEPTH, Vector2(0.0, 0.45))
	reed.set_rule_fade(PlantSpecies.RULE_WATER_DEPTH, 0.15)
	reed.set_rule_range(PlantSpecies.RULE_WATER_DISTANCE, Vector2(-100.0, 3.0))
	reed.set_rule_fade(PlantSpecies.RULE_WATER_DISTANCE, 1.5)
	reed.visibility_range = 60.0
	if "water_flow_range" in lily:
		reed.set("water_flow_range", lily.get("water_flow_range"))
		reed.set("water_flow_fade", lily.get("water_flow_fade"))
	var rush := PlantSpecies.new()
	rush.meshes = _variants(PlantGenerator.PRESET_RUSH, 3)
	rush.spacing = 0.8
	rush.footprint = 0.3
	rush.density = 0.8
	rush.patch_scale = 4.0
	rush.patch_cover = 0.5
	rush.patch_seed = 87
	rush.set_rule_range(PlantSpecies.RULE_WATER_DISTANCE, Vector2(0.3, 9.0))
	rush.set_rule_fade(PlantSpecies.RULE_WATER_DISTANCE, 2.0)
	rush.visibility_range = 40.0
	return [lily, cattail, reed, rush]

# Stand-in trees (trunk and a crown blob) until stage 3b grows real ones: they only cast the shade.
# The bamboo shot's coppice across the meadow (see the eye search): its own field, placed once the view is known.
# The ground's own data map over the whole ground (GROUND runs past the groves' map), for what stands past it.
func _ground_map(p_bake := true) -> TerrainDataMap3D:
	var fm: TerrainDataMap3D = get_node_or_null("GroundMap")
	if not fm:
		fm = TerrainDataMap3D.new()
		fm.name = "GroundMap"
		fm.size = maxf(SIZE, GROUND)
		fm.resolution = int(fm.size * 2.0)
		fm.water_sources = [] if river else [NodePath("../Pond")]
		add_child(fm)
	if p_bake and not fm.is_baked():
		fm.bake()
	return fm

# Plants close by (Paulo, 2 Dec: "some closer vegetation", kept with round 16's bamboo tree line): the survey's
# upright plants (silver grass, mugwort, paspalum, goldenrod, the species the meadow's mix already holds, at its own
# spacings and sizes) in small patches 1.5 to 3 m off in the frame's open right side, where the eye's own patches left
# none. Their own field and map: the eye stands at the groves' map's edge. Patch sizes and places drawn.
func _near_plants() -> void:
	var b3 := cam.global_transform.basis
	var fw := Vector2(-b3.z.x, -b3.z.z).normalized()
	var rt := Vector2(b3.x.x, b3.x.z).normalized()
	var eye := Vector2(cam.global_position.x, cam.global_position.z)
	var ups := []
	for sp in cover.biome.species:
		if (sp as PlantSpecies).has_meta("near_upright"):
			ups.append(sp)
	# [ahead, right, radius] per species in the list's order (silver grass, mugwort, paspalum, goldenrod).
	# The portrait frame is 22 degrees each side of the view: a point stays in it while right / ahead < 0.41. Within
	# about 3 m: the ground falls away ahead of this eye, so the cut plants (0.4 to 0.9 m) only stand over the skyline,
	# against the sky as in the clip, close by; further out they sink into the dark sward unseen (tried 2 to 6 m).
	var discs := [[[2.2, 0.5, 1.5], [3.2, 1.0, 1.5]], [[1.5, 0.3, 0.9]], [[1.8, 0.6, 0.8]], [[2.6, 0.7, 0.9]]]
	var species := []
	for i in mini(ups.size(), discs.size()):
		var sp: PlantSpecies = (ups[i] as PlantSpecies).duplicate()
		var anchors := PackedVector3Array()
		for d in discs[i]:
			var c: Vector2 = eye + fw * d[0] + rt * d[1]
			anchors.append(Vector3(c.x, c.y, d[2]))
		sp.patch_scale = 20.0
		sp.patch_cover = 0.0
		sp.drift_scale = 0.0
		sp.patch_anchors = anchors
		species.append(sp)
	# The clip's nearest clumps: long flat blades arching over, a sedge's habit. Here the paddy-levee sedge (Carex
	# dimorpholepis, PlantGenerator.PRESET_NODDING_SEDGE), a tussock of paddy levees (botanic.jp). Not in Ishida's
	# levee-grassland list (no share measured): placed by the eye only, where the clip shows such clumps (Paulo, 2 Dec).
	# Spacing a tussock's 0.35 m and density drawn.
	if not OS.get_environment("GRASS_DIAG").contains("nosedge"):
		var sedge := PlantSpecies.new()
		sedge.meshes = _variants(PlantGenerator.PRESET_NODDING_SEDGE, 3)
		sedge.spacing = 0.35
		sedge.footprint = 0.1
		sedge.density = 0.8
		sedge.visibility_range = 15.0
		var sa := PackedVector3Array()
		for d in [[1.4, -0.35, 0.8], [2.4, 0.3, 0.9], [3.4, -0.9, 0.9]]:
			var c: Vector2 = eye + fw * d[0] + rt * d[1]
			sa.append(Vector3(c.x, c.y, d[2]))
		sedge.patch_scale = 20.0
		sedge.patch_cover = 0.0
		sedge.patch_anchors = sa
		species.append(sedge)
	var f := VegetationField3D.new()
	f.name = "NearPlants"
	f.far_volume = false
	f.populate_on_ready = false
	f.tile_size = 4.0
	if OS.get_cmdline_user_args().has("--no-draw-blocks") and "draw_block_size" in f:
		f.draw_block_size = 0.0
	var b := Biome.new()
	b.species = species
	f.biome = b
	add_child(f)
	# Its own small map round the eye: patch_cover 0 still leaves the noise's rare peaks, which over the whole ground
	# came to hundreds of plants.
	var nm := TerrainDataMap3D.new()
	nm.name = "NearMap"
	nm.size = 16.0
	nm.resolution = 32
	nm.water_sources = [] if river else [NodePath("../Pond")]
	add_child(nm)
	nm.global_position = Vector3(eye.x + fw.x * 4.0, 0.0, eye.y + fw.y * 4.0)
	nm.bake()
	f.data_map = f.get_path_to(nm)
	f.populate()
	var counts := []
	for i in species.size():
		counts.append(f.get_placements(i).size())
	print("GRASS_BAMBOO_NEAR plants by the eye (silver grass, mugwort, paspalum, goldenrod, sedge): %s" % [counts])
	if species.size() > 0 and f.get_placements(0).size() > 0:
		var p0: Vector3 = f.get_placements(0)[0]
		print("GRASS_BAMBOO_NEAR first silver grass at %s (ground %.2f), on screen %s, eye %s" % [p0, height(p0.x, p0.z), cam.unproject_position(p0 + Vector3(0, 0.3, 0)).round(), cam.global_position])
	for _w in 25:
		await get_tree().process_frame
	var mmi := 0
	var inst := 0
	for ch in f.find_children("*", "MultiMeshInstance3D", true, false):
		mmi += 1
		inst += (ch as MultiMeshInstance3D).multimesh.instance_count if (ch as MultiMeshInstance3D).multimesh else 0
	print("GRASS_BAMBOO_NEAR drawn: %d multimeshes, %d instances, field visible %s" % [mmi, inst, f.is_visible_in_tree()])

func _far_oaks(eye: Vector2, fw: Vector2, rt: Vector2) -> void:
	# The coppice's discs, picked in the frame: the reference's oaks stand centre-right across the meadow, 20 to 45 m
	# out. Each target is a fraction of the frame's width; its disc is the nearest open meadow (no bamboo: the groves'
	# culms keep other trees off their ground) on the ground, off the pond's shore, 10 m from the others. The ground
	# runs past the groves' map (GROUND), so the coppice gets its own map over the whole of it.
	var fm := _ground_map()
	# Where a point falls across the frame (0 left, 1 right), from the camera's own basis and vertical field of view.
	var vs: Vector2 = cam.get_viewport().get_visible_rect().size
	var half_w: float = tan(deg_to_rad(cam.fov * 0.5)) * vs.x / vs.y
	var inv: Transform3D = cam.global_transform.affine_inverse()
	var grove: PlantSpecies = get_node("Cover").biome.species[0] if has_node("Cover") else null
	var cands := []
	var gext := maxf(SIZE, GROUND)
	var gx := -gext * 0.5 + 6.0
	while gx < gext * 0.5 - 6.0:
		var gz := -gext * 0.5 + 6.0
		while gz < gext * 0.5 - 6.0:
			var c := Vector2(gx, gz)
			var d := c.distance_to(eye)
			var p := Vector3(c.x, height(c.x, c.y), c.y)
			var lp: Vector3 = inv * p
			# Dry ground: oaks stand off the pond's shore (none within 6 m of the water).
			if d > 20.0 and d < 46.0 and lp.z < -1.0 and fm.get_water_distance_at(p) > 6.0:
				var open := true
				for k in 5:
					var o := Vector2.ZERO if k == 0 else Vector2(4.0, 0.0).rotated(k * PI * 0.5)
					var on_map: bool = absf(c.x + o.x) < SIZE * 0.5 and absf(c.y + o.y) < SIZE * 0.5 # No culms past it.
					if grove and on_map and grove.get_patch_weight(Vector3(c.x + o.x, 0.0, c.y + o.y)) > 0.05:
						open = false
				if open:
					cands.append([c, 0.5 + 0.5 * (lp.x / -lp.z) / half_w, d])
			gz += 2.0
		gx += 2.0
	var discs := [[], []]
	var picked := []
	var i := 0
	for t in [0.55, 0.68, 0.8, 0.62, 0.9]:
		var best = null
		var best_cost := INF
		for cd in cands:
			var far_enough := true
			for q in picked:
				if (cd[0] as Vector2).distance_to(q) < 10.0:
					far_enough = false
			var cost: float = absf(cd[1] - t) + absf(cd[2] - 34.0) / 100.0
			if far_enough and cost < best_cost:
				best_cost = cost
				best = cd
		if best == null:
			print("GRASS_BAMBOO_OAK_DISC none open near %.2f of the frame" % t)
			continue
		picked.append(best[0])
		discs[i % 2].append(best)
		i += 1
	var species := []
	for spec in [[TreeGenerator.PRESET_KONARA_OAK, 8, discs[0], 8.0], [TreeGenerator.PRESET_SAWTOOTH_OAK, 10, discs[1], 6.0]]:
		var tg := TreeGenerator.new()
		tg.preset = spec[0]
		tg.cut_height = 0.2
		tg.cut_cycle = 18
		tg.cut_since = spec[1]
		tg.fire_variants = false
		tg.lightning_variants = false
		# Its meshes only: make_species' climate envelope (a range estimate) is for the bench's own latitude.
		var sp := PlantSpecies.new()
		var ms: Array[Mesh] = []
		for v in 2:
			tg.seed = 11 + v
			ms.append(tg.generate())
		sp.meshes = ms
		sp.spacing = 4.0 # Coppice stools (drawn: no measured stool density found).
		sp.footprint = 1.0
		sp.density = 0.9
		sp.scale_range = Vector2(0.9, 1.1)
		sp.visibility_range = 200.0
		var anchors := PackedVector3Array()
		for cd in spec[2]:
			anchors.append(Vector3(cd[0].x, cd[0].y, spec[3]))
		sp.patch_scale = 20.0
		sp.patch_cover = 0.0
		sp.patch_anchors = anchors
		for cd in spec[2]:
			var c: Vector2 = cd[0]
			print("GRASS_BAMBOO_OAK_DISC frame x %.2f (%.0f, %.0f) %.0f m out, ground %.2f m, water %.1f m away, grove %.2f" % [cd[1], c.x, c.y, c.distance_to(eye), height(c.x, c.y), fm.get_water_distance_at(Vector3(c.x, 0.0, c.y)), (get_node("Cover").biome.species[0] as PlantSpecies).get_patch_weight(Vector3(c.x, 0.0, c.y))])
		species.append(sp)
	var f := VegetationField3D.new()
	f.name = "FarOaks"
	f.far_volume = false
	f.populate_on_ready = false
	var b := Biome.new()
	b.species = species
	f.biome = b
	add_child(f)
	f.data_map = f.get_path_to(fm)
	f.populate()
	for _w in 30:
		await get_tree().process_frame
	print("GRASS_BAMBOO_OAKS %d konara, %d sawtooth" % [f.get_placements(0).size(), f.get_placements(1).size()])
	for si in 2:
		for t in f.get_placements(si):
			var o: Vector3 = t
			var top := o + Vector3(0, 6, 0)
			print("GRASS_BAMBOO_OAK_AT %s base px %s top px %s behind %s" % [o.round(), cam.unproject_position(o).round(), cam.unproject_position(top).round(), cam.is_position_behind(o)])


func _tree_species() -> PlantSpecies:
	var st := SurfaceTool.new()
	var am := ArrayMesh.new()
	var trunk := CylinderMesh.new()
	trunk.top_radius = 0.18
	trunk.bottom_radius = 0.32
	trunk.height = 9.0
	var bark := StandardMaterial3D.new()
	bark.albedo_color = Color(0.17, 0.14, 0.11)
	bark.roughness = 0.9
	st.append_from(trunk, 0, Transform3D(Basis(), Vector3(0, 4.5, 0)))
	st.commit(am)
	am.surface_set_material(0, bark)
	var crown := SphereMesh.new()
	crown.radius = 3.6
	crown.height = 5.5
	var leaves := StandardMaterial3D.new()
	leaves.albedo_color = Color(0.09, 0.15, 0.05)
	leaves.roughness = 0.8
	st = SurfaceTool.new()
	st.append_from(crown, 0, Transform3D(Basis(), Vector3(0, 9.5, 0)))
	st.commit(am)
	am.surface_set_material(1, leaves)
	var tree := PlantSpecies.new()
	tree.meshes = [am]
	tree.spacing = 6.0
	tree.footprint = 1.0
	tree.density = 0.9
	tree.scale_range = Vector2(0.85, 1.15)
	tree.patch_scale = 30.0
	tree.patch_cover = 0.45
	tree.patch_seed = 3
	tree.set_rule_range(PlantSpecies.RULE_WATER_DISTANCE, Vector2(6.0, 1000000.0))
	tree.set_rule_fade(PlantSpecies.RULE_WATER_DISTANCE, 3.0)
	tree.canopy_radius = 3.6
	tree.canopy_opacity = 0.9
	return tree

# The floor for --stand from PlantGenerator.make_floor(); the bench's own set without one.
func _stand_floor() -> Array:
	var sets := {"beech": PlantGenerator.FLOOR_BEECH, "oak": PlantGenerator.FLOOR_OAK_MIXED,
			"spruce": PlantGenerator.FLOOR_MONTANE_CONIFER, "mixed": PlantGenerator.FLOOR_MONTANE_CONIFER,
			"pine": PlantGenerator.FLOOR_PINE_HEATH, "larch": PlantGenerator.FLOOR_SUBALPINE}
	if not stand_set or not sets.has(stand):
		return _floor_species()
	return Array(PlantGenerator.make_floor(sets[stand], 3, not notex, 0.0 if no_impostors else 15.0, bench_season))

# The wood's stand-in trees by --stand. Conifers set canopy_conifer, which the floor reads.
func _stand_trees() -> Array:
	if deer_wood >= 0.0:
		# Real trees (TreeGenerator.make_stand), one mesh a species, no near leaf cards (memory).
		var tg := TreeGenerator.new()
		tg.near_leaf_range = 0.0
		tg.near_needle_range = 0.0
		tg.fire_variants = false
		tg.lightning_variants = false
		var which := TreeGenerator.STAND_DEER_WOOD if deer_wood > 0.0 else TreeGenerator.STAND_BEECH
		# One variant a species: what the wood drew before, when growing its edge cut the stand's lists to one.
		var tb: Biome = tg.make_stand(which, 1)
		deer_trees = Array(tb.species)
		# The clearing's edge (make_edge, by the canopy's edge distance): unbrowsed, a mantle of shrubs and low-limbed
		# edge trees; under the deer, edge trees clipped to the browse line and no mantle.
		var eb: Biome = tg.make_edge(which, 1)
		deer_trees += Array(eb.species) # Edge trees and mantle too: none stands in the open clearing.
		return deer_trees
	match stand:
		"spruce", "larch": return [_conifer_species(false)]
		"pine": return [_conifer_species(true)]
		"mixed":
			var b := _tree_species()
			b.patch_seed = 5
			var c := _conifer_species(false)
			c.patch_seed = 3
			return [b, c]
	return [_tree_species()]

# Spruce: a dark narrow cone to the ground's shade, dense; pine: a high, flat, open crown on a
# long bare trunk, letting 10 to 30% of the light through.
func _conifer_species(pine: bool) -> PlantSpecies:
	var st := SurfaceTool.new()
	var am := ArrayMesh.new()
	var trunk := CylinderMesh.new()
	trunk.top_radius = 0.12 if pine else 0.1
	trunk.bottom_radius = 0.28
	trunk.height = 14.0 if pine else 12.0
	var bark := StandardMaterial3D.new()
	bark.albedo_color = Color(0.3, 0.17, 0.09) if pine else Color(0.16, 0.12, 0.1)
	bark.roughness = 0.9
	st.append_from(trunk, 0, Transform3D(Basis(), Vector3(0, trunk.height * 0.5, 0)))
	st.commit(am)
	am.surface_set_material(0, bark)
	var leaves := StandardMaterial3D.new()
	leaves.albedo_color = Color(0.07, 0.12, 0.05) if pine else Color(0.04, 0.08, 0.04)
	leaves.roughness = 0.8
	st = SurfaceTool.new()
	if pine:
		var crown := SphereMesh.new()
		crown.radius = 3.4
		crown.height = 3.0
		st.append_from(crown, 0, Transform3D(Basis(), Vector3(0, 14.5, 0)))
	else:
		var crown := CylinderMesh.new()
		crown.top_radius = 0.0
		crown.bottom_radius = 2.8
		crown.height = 10.0
		# Lower branches die off in a closed stand: the live crown starts a few metres up.
		st.append_from(crown, 0, Transform3D(Basis(), Vector3(0, 9.0, 0)))
	st.commit(am)
	am.surface_set_material(1, leaves)
	var tree := PlantSpecies.new()
	tree.meshes = [am]
	tree.spacing = 6.5 if pine else 5.0
	tree.footprint = 1.0
	tree.density = 0.9
	tree.scale_range = Vector2(0.85, 1.15)
	tree.patch_scale = 30.0
	tree.patch_cover = 0.45
	tree.patch_seed = 3
	tree.set_rule_range(PlantSpecies.RULE_WATER_DISTANCE, Vector2(6.0, 1000000.0))
	tree.set_rule_fade(PlantSpecies.RULE_WATER_DISTANCE, 3.0)
	tree.canopy_radius = 3.4 if pine else 2.8
	tree.canopy_opacity = 0.55 if pine else 0.95
	tree.canopy_conifer = true
	return tree

# Forest floor (docs/ideas/forest-floor.md; vegetation-placement.md, "Canopy shade rule"): litter everywhere in
# shade, bilberry and fern in drifts, moss in the deepest shade.
func _floor_species() -> Array:
	var fern := PlantSpecies.new()
	fern.meshes = _variants(PlantGenerator.PRESET_FERN, 3)
	fern.spacing = 0.9
	fern.footprint = 0.3
	fern.density = 0.9
	fern.scale_range = Vector2(1.3, 2.0)
	fern.patch_scale = 6.0
	fern.patch_cover = 0.6
	fern.patch_seed = 61
	fern.set_rule_range(PlantSpecies.RULE_SHADE, Vector2(0.35, 1.0))
	fern.set_rule_fade(PlantSpecies.RULE_SHADE, 0.15)
	fern.visibility_range = 35.0
	var bilberry := PlantSpecies.new()
	bilberry.meshes = _variants(PlantGenerator.PRESET_BILBERRY, 3)
	bilberry.spacing = 0.35
	bilberry.footprint = 0.12
	bilberry.density = 0.9
	bilberry.patch_scale = 7.0
	bilberry.patch_cover = 0.6
	bilberry.scale_range = Vector2(1.0, 1.4)
	bilberry.patch_seed = 71
	bilberry.set_rule_range(PlantSpecies.RULE_SHADE, Vector2(0.3, 1.0))
	bilberry.set_rule_fade(PlantSpecies.RULE_SHADE, 0.15)
	# Acid needle litter: bilberry carpets under pine and spruce, scarce under beech.
	bilberry.set_rule_range(PlantSpecies.RULE_CONIFER, Vector2(0.4, 1.0))
	bilberry.set_rule_fade(PlantSpecies.RULE_CONIFER, 0.3)
	bilberry.visibility_range = 25.0
	var moss := PlantSpecies.new()
	moss.meshes = _variants(PlantGenerator.PRESET_MOSS, 3)
	moss.spacing = 0.3
	moss.footprint = 0.0
	moss.density = 0.8
	moss.scale_range = Vector2(0.8, 1.6)
	moss.patch_scale = 4.0
	moss.patch_cover = 0.4
	moss.patch_seed = 81
	moss.set_rule_range(PlantSpecies.RULE_SHADE, Vector2(0.6, 1.0))
	moss.set_rule_fade(PlantSpecies.RULE_SHADE, 0.15)
	moss.visibility_range = 15.0
	var litter := PlantSpecies.new()
	litter.meshes = _variants(PlantGenerator.PRESET_LEAF_LITTER, 3)
	litter.spacing = 0.2
	litter.footprint = 0.0
	litter.density = 0.6 # The ground's shader carries the leaf carpet; these give it relief.
	litter.scale_range = Vector2(1.2, 1.8)
	litter.set_rule_range(PlantSpecies.RULE_SHADE, Vector2(0.3, 1.0))
	litter.set_rule_fade(PlantSpecies.RULE_SHADE, 0.2)
	litter.set_rule_range(PlantSpecies.RULE_CONIFER, Vector2(0.0, 0.5))
	litter.set_rule_fade(PlantSpecies.RULE_CONIFER, 0.15)
	litter.visibility_range = 15.0
	# Needles and cones over the duff under conifers. The feather moss carpet itself is the
	# ground's (its drifts in forest_floor()); a 3D carpet with an outline read as dark holes.
	var needles := PlantSpecies.new()
	needles.meshes = _variants(PlantGenerator.PRESET_NEEDLE_LITTER, 3)
	needles.spacing = 0.35
	needles.footprint = 0.0
	needles.density = 0.8
	needles.scale_range = Vector2(0.8, 1.3)
	needles.set_rule_range(PlantSpecies.RULE_SHADE, Vector2(0.3, 1.0))
	needles.set_rule_fade(PlantSpecies.RULE_SHADE, 0.2)
	needles.set_rule_range(PlantSpecies.RULE_CONIFER, Vector2(0.5, 1.0))
	needles.set_rule_fade(PlantSpecies.RULE_CONIFER, 0.15)
	needles.visibility_range = 15.0
	var carpet := PlantSpecies.new()
	carpet.meshes = _variants(PlantGenerator.PRESET_FEATHER_MOSS, 3)
	carpet.spacing = 0.55
	carpet.footprint = 0.0
	carpet.density = 0.5
	carpet.scale_range = Vector2(0.9, 1.5)
	carpet.patch_scale = 5.0
	carpet.patch_cover = 0.5
	carpet.patch_seed = 83
	carpet.set_rule_range(PlantSpecies.RULE_SHADE, Vector2(0.5, 1.0))
	carpet.set_rule_fade(PlantSpecies.RULE_SHADE, 0.15)
	carpet.set_rule_range(PlantSpecies.RULE_CONIFER, Vector2(0.5, 1.0))
	carpet.set_rule_fade(PlantSpecies.RULE_CONIFER, 0.2)
	carpet.visibility_range = 20.0
	# Fallen twigs in every stand.
	var twigs := PlantSpecies.new()
	twigs.meshes = _variants(PlantGenerator.PRESET_TWIGS, 3)
	twigs.spacing = 0.9
	twigs.footprint = 0.0
	twigs.density = 0.5
	twigs.set_rule_range(PlantSpecies.RULE_SHADE, Vector2(0.3, 1.0))
	twigs.set_rule_fade(PlantSpecies.RULE_SHADE, 0.2)
	twigs.visibility_range = 18.0
	# Shade herbs: wood sorrel in patches, beech and spruce seedlings waiting for a gap.
	var sorrel := PlantSpecies.new()
	sorrel.meshes = _variants(PlantGenerator.PRESET_WOOD_SORREL, 3)
	sorrel.spacing = 0.25
	sorrel.footprint = 0.1
	sorrel.density = 0.9
	sorrel.patch_scale = 3.0
	sorrel.patch_cover = 0.35
	sorrel.patch_seed = 87
	sorrel.set_rule_range(PlantSpecies.RULE_SHADE, Vector2(0.55, 1.0))
	sorrel.set_rule_fade(PlantSpecies.RULE_SHADE, 0.15)
	sorrel.visibility_range = 18.0
	var seedling := PlantSpecies.new()
	seedling.meshes = _variants(PlantGenerator.PRESET_SEEDLING, 4)
	seedling.spacing = 0.8
	seedling.footprint = 0.15
	seedling.density = 0.5
	seedling.patch_scale = 5.0
	seedling.patch_cover = 0.3
	seedling.patch_seed = 89
	seedling.set_rule_range(PlantSpecies.RULE_SHADE, Vector2(0.4, 0.97))
	seedling.set_rule_fade(PlantSpecies.RULE_SHADE, 0.1)
	seedling.visibility_range = 30.0
	# Woodland edge (fringe and mantle): bracken stands, bramble and foxglove where the light
	# falls off under the outer crowns, between the meadow and the forest floor.
	var bracken := PlantSpecies.new()
	bracken.meshes = _variants(PlantGenerator.PRESET_BRACKEN, 3)
	bracken.spacing = 0.7
	bracken.footprint = 0.3
	bracken.density = 0.9
	bracken.scale_range = Vector2(0.9, 1.3)
	bracken.patch_scale = 9.0
	bracken.patch_cover = 0.55
	bracken.patch_seed = 91
	bracken.set_rule_range(PlantSpecies.RULE_SHADE, Vector2(0.1, 0.8))
	bracken.set_rule_fade(PlantSpecies.RULE_SHADE, 0.15)
	bracken.visibility_range = 45.0
	bracken.sward_shade = 0.0 if no_sward else 0.85 # The grass thins out under the stands (undergrowth_field).
	var bramble := PlantSpecies.new()
	bramble.meshes = _variants(PlantGenerator.PRESET_BRAMBLE, 3)
	bramble.spacing = 1.4
	bramble.footprint = 0.6
	bramble.density = 0.8
	bramble.scale_range = Vector2(0.8, 1.2)
	bramble.patch_scale = 7.0
	bramble.patch_cover = 0.4
	bramble.patch_seed = 93
	bramble.set_rule_range(PlantSpecies.RULE_SHADE, Vector2(0.05, 0.7))
	bramble.set_rule_fade(PlantSpecies.RULE_SHADE, 0.15)
	bramble.visibility_range = 45.0
	bramble.sward_shade = 0.0 if no_sward else 0.7
	var foxglove := PlantSpecies.new()
	foxglove.meshes = _variants(PlantGenerator.PRESET_FOXGLOVE, 3)
	foxglove.spacing = 0.8
	foxglove.footprint = 0.2
	foxglove.density = 0.5
	foxglove.patch_scale = 6.0
	foxglove.patch_cover = 0.3
	foxglove.patch_seed = 97
	foxglove.set_rule_range(PlantSpecies.RULE_SHADE, Vector2(0.1, 0.7))
	foxglove.set_rule_fade(PlantSpecies.RULE_SHADE, 0.1)
	foxglove.visibility_range = 40.0
	return [bramble, bracken, foxglove, fern, seedling, bilberry, sorrel, moss, twigs, litter, needles]

func _ground_mesh() -> Mesh:
	var st := SurfaceTool.new()
	st.begin(Mesh.PRIMITIVE_TRIANGLES)
	var gext := maxf(SIZE, GROUND)
	var res := int(gext * 96.0 / SIZE)
	var step := gext / res
	for z in res:
		for x in res:
			var x0 := -gext * 0.5 + x * step
			var z0 := -gext * 0.5 + z * step
			var q := [Vector3(x0, height(x0, z0), z0), Vector3(x0 + step, height(x0 + step, z0), z0),
					Vector3(x0 + step, height(x0 + step, z0 + step), z0 + step), Vector3(x0, height(x0, z0 + step), z0 + step)]
			for i in [0, 1, 2, 0, 2, 3]:
				st.add_vertex(q[i])
	st.generate_normals()
	return st.commit()

# Updates a field until nothing has been built for 20 updates and a quarter of a second: tiles are filled on workers and come
# when they are ready, the old ones drawn until then. Nothing is drawn meanwhile (a software renderer takes seconds a frame).
func _grass_settle(field: GrassField3D) -> void:
	var drawn := RenderingServer.render_loop_enabled
	RenderingServer.render_loop_enabled = false
	var builds := field.get_tile_builds()
	var quiet := 0
	var since := Time.get_ticks_msec()
	while quiet < 20 or Time.get_ticks_msec() - since < 250:
		field.update_at(cam.global_position)
		await get_tree().process_frame
		quiet += 1
		if field.get_tile_builds() != builds:
			builds = field.get_tile_builds()
			quiet = 0
			since = Time.get_ticks_msec()
	RenderingServer.render_loop_enabled = drawn

func _fill_compare(field: GrassField3D, label: String) -> void:
	await _grass_settle(field)
	var gpu_set := _blade_keys(field)
	var t0 := Time.get_ticks_usec()
	field.gpu_fill = false
	for i in 20:
		field.update_at(cam.global_position)
	var cpu_ms := (Time.get_ticks_usec() - t0) / 1000.0
	await _grass_settle(field)
	var cpu_set := _blade_keys(field)
	var same := 0
	for k in gpu_set:
		if cpu_set.has(k): same += 1
	var match_share := float(same) / maxf(cpu_set.size(), 1.0)
	_check("GPU fill matches the CPU blades (%s)" % label, absf(gpu_set.size() - cpu_set.size()) < cpu_set.size() * 0.03 and match_share > 0.97, "gpu %d cpu %d shared %.3f" % [gpu_set.size(), cpu_set.size(), match_share])
	t0 = Time.get_ticks_usec()
	field.gpu_fill = true
	for i in 20:
		field.update_at(cam.global_position)
	print("GRASS_FILL_MS %s cpu=%.1f gpu=%.1f (main thread, whole field)" % [label, cpu_ms, (Time.get_ticks_usec() - t0) / 1000.0])
	await _grass_settle(field)

# Live blades of a field as keys (position to the millimetre, height and width to 0.1 mm).
func _blade_keys(field: GrassField3D) -> Dictionary:
	var keys := {}
	for ch in field.get_children(true):
		if ch is MultiMeshInstance3D:
			var mm: MultiMesh = ch.multimesh
			var buf := RenderingServer.multimesh_get_buffer(mm.get_rid())
			for i in mm.instance_count:
				var b := i * 16
				if buf[b] == 0.0 and buf[b + 2] == 0.0:
					continue
				keys[Vector4i(roundi(buf[b + 3] * 1000.0), roundi(buf[b + 7] * 1000.0), roundi(buf[b + 11] * 1000.0), roundi(buf[b + 12] * 10000.0))] = true
	return keys

func _check(label: String, ok: bool, value) -> void:
	print("%s %s: %s" % ["PASS" if ok else "FAIL", label, str(value)])
	if not ok:
		fails += 1

# Hay meadows (GrassField3D.hay_meadows): days since mown inside a meadow, fixed or by the calendar (the season's day
# of the year, none before the mowing day); -1 outside.
func _hay_checks() -> void:
	var g := GrassField3D.new()
	var sq := PackedVector2Array([Vector2(0, 0), Vector2(20, 0), Vector2(20, 20), Vector2(0, 20)])
	g.hay_meadows = [{"polygon": sq, "row_angle": 0.3, "days": 2.0}, {"polygon": Transform2D(0.0, Vector2(40, 0)) * sq, "mow_day": 170}]
	var a := g.get_mown_days_at(Vector3(5, 0, 5))
	var b := g.get_mown_days_at(Vector3(50, 0, 5))
	var c := g.get_mown_days_at(Vector3(30, 0, 5))
	_check("hay meadows: days since mown inside a meadow (fixed 2; calendar without a season: not mown), -1 outside",
			a == 2.0 and b == -1.0 and c == -1.0 and g.hay_meadows.size() == 2, [a, b, c])
	g.free()

# The sward through the year (docs/ideas/vegetation-seasons.md, step 1): greenness from the
# season state's soil moisture and temperature, into the blades' and ground's dryness.
func _season_checks() -> void:
	var g := func(t: float, m: float) -> float:
		return GrassField3D.season_greenness({"temperature": t, "soil_moisture": m})
	_check("season: mild wet winter stays green", g.call(5.0, 0.9) > 0.95, g.call(5.0, 0.9))
	_check("season: hard winter goes tan", g.call(-7.0, 0.9) < 0.1, g.call(-7.0, 0.9))
	_check("season: summer drought browns it", g.call(20.0, 0.08) < 0.01, g.call(20.0, 0.08))
	_check("season: a dry spell half browns it", absf(g.call(20.0, 0.25) - 0.5) < 0.1, g.call(20.0, 0.25))
	_check("season: no season, as set", GrassField3D.season_greenness({}) == 1.0, GrassField3D.season_greenness({}))
	if ClassDB.class_has_method("GrassField3D", "season_height_for"):
		var sh := [GrassField3D.season_height_for({"forcing": 0.0, "day_of_year": 15, "senescence": 0.0}), GrassField3D.season_height_for({"forcing": 300.0, "day_of_year": 120}), GrassField3D.season_height_for({"forcing": 900.0, "day_of_year": 190, "senescence": 0.0}), GrassField3D.season_height_for({"forcing": 1700.0, "day_of_year": 355, "senescence": 1200.0}), GrassField3D.season_height_for({})]
		_check("season height: short in winter, regrowing in spring, full in summer, short again by December, 1 with no season", sh[0] < 0.4 and sh[1] > sh[0] and sh[1] < sh[2] and sh[2] == 1.0 and sh[3] < 0.4 and sh[4] == 1.0, sh)
	var base := grass.dryness
	grass.dryness = 0.2
	grass.season_response = 1.0
	# The field's own read of a WeatherMap3D, through the effective dryness.
	var wm := WeatherMap3D.new()
	wm.name = "Seasons"
	add_child(wm)
	grass.season_source = grass.get_path_to(wm)
	print("GRASS_SEASON day=%d season=%s green=%.3f dryness=%.3f" % [wm.get_day_of_year(), str(wm.get_season()), grass.get_season_green(), grass.get_effective_dryness()])
	grass.season_source = NodePath()
	wm.queue_free()
	grass.dryness = base

# Bracken stands shade the sward out (GrassField3D.undergrowth_field, PlantSpecies.sward_shade):
# under the stands the blades thin by the shade, in the open they are as before.
# Mounds (PlantGenerator.make_mounds) the undergrowth field places: their "sward_mound" discs keep the blades out, and
# the grass comes back when they go.
# Storm lodging (docs/ideas/vegetation.md, "Storm lodging"): an hour of a wet gale lays the tall meadow down in
# patches along the wind; ten calm, dry days later it stands again.
func _lodging_check(c: Vector2) -> void:
	var stub := StormWeather.new()
	WorldContracts.set_weather(stub)
	grass.advance_lodging(3600.0)
	var n := 0
	var sum := 0.0
	var low := 0
	var along := 0.0
	for z in range(-60, 61, 4):
		for x in range(-60, 61, 4):
			var l: Vector3 = grass.get_lodging_at(Vector3(c.x + x, 0, c.y + z))
			n += 1
			sum += l.x
			if l.x < 0.2:
				low += 1
			if l.x > 0.0:
				along += l.y * l.x
	var mean := sum / n
	along /= maxf(sum, 1e-4)
	var rect: Vector4 = grass.get_material().get_shader_parameter("lodge_rect")
	_check("lodging: a wet gale lays the meadow down in patches (mean > 0.3, some cells standing) along the wind (+x)", mean > 0.3 and low > 0 and low < n and along > 0.6 and rect.z > 0.0, "mean %.2f, standing %d of %d, along +x %.2f, map %s" % [mean, low, n, along, rect])
	stub.storm = false
	for d in 10:
		grass.advance_lodging(86400.0)
	var most := 0.0
	for z in range(-60, 61, 4):
		for x in range(-60, 61, 4):
			most = maxf(most, grass.get_lodging_at(Vector3(c.x + x, 0, c.y + z)).x)
	rect = grass.get_material().get_shader_parameter("lodge_rect")
	_check("lodging: ten calm dry days later the meadow stands again (most < 0.05, no map)", most < 0.05 and rect.z == 0.0, "most %.3f, map %s" % [most, rect])
	WorldContracts.set_weather(null)

func _mound_check(c: Vector2) -> void:
	var mf := VegetationField3D.new()
	mf.far_volume = false
	mf.populate_on_ready = false
	var sp := PlantSpecies.new()
	sp.meshes = [BoxMesh.new()]
	sp.spacing = 2.5
	sp.scale_range = Vector2(1.0, 1.0)
	sp.set_meta("sward_mound", 0.4)
	var mb := Biome.new()
	mb.species = [sp]
	mf.biome = mb
	add_child(mf)
	mf.data_map = mf.get_path_to(dm)
	mf.populate()
	var was := grass.undergrowth_field
	grass.undergrowth_field = grass.get_path_to(mf)
	var count := func() -> Array:
		var discs := PackedVector3Array()
		for q in mf.get_placements(0):
			if Vector2(q.x, q.z).distance_to(c) < 9.0: # Only the ones over the counted blades (GDScript loops are slow).
				discs.append(q)
		var inside := 0
		var by := 0
		for ch in grass.get_children(true):
			if ch is MultiMeshInstance3D:
				var mm: MultiMesh = ch.multimesh
				for i in mm.instance_count:
					var xf := mm.get_instance_transform(i)
					if xf.basis.x.length_squared() == 0.0 or Vector2(xf.origin.x, xf.origin.z).distance_to(c) > 8.0:
						continue
					for q in discs:
						var d := Vector2(xf.origin.x - q.x, xf.origin.z - q.z).length() - 0.4 * 0.9
						if d < 0.019:
							inside += 1
						elif d < 0.2:
							by += 1
		return [inside, by, discs.size()]
	for i in 40: # The fields poll their mounds twice a second.
		await get_tree().process_frame
		grass.update_at(cam.global_position)
		if i == 20:
			await get_tree().create_timer(0.6).timeout
	var on: Array = count.call()
	grass.undergrowth_field = was
	mf.free()
	for i in 40:
		await get_tree().process_frame
		grass.update_at(cam.global_position)
		if i == 20:
			await get_tree().create_timer(0.6).timeout
	_check("no grass under a mound (sward_mound), grass up to its foot", on[2] > 5 and on[0] == 0 and on[1] > 10, on)

func _sward_shade_check(c: Vector2, open_density: float) -> void:
	var brk := VegetationField3D.new()
	brk.far_volume = false # Not under test here.
	brk.name = "BrackenStands"
	brk.populate_on_ready = false
	var sp := PlantSpecies.new()
	var bm := BoxMesh.new()
	bm.size = Vector3(0.3, 0.6, 0.3)
	sp.meshes = [bm]
	sp.spacing = 0.7
	sp.patch_scale = 6.0
	sp.patch_cover = 0.5
	sp.patch_seed = 11
	sp.sward_shade = 0.85
	sp.litter_color = Color(0.30, 0.13, 0.045, 0.95)
	var bb := Biome.new()
	bb.species = [sp]
	brk.biome = bb
	add_child(brk)
	brk.data_map = brk.get_path_to(dm)
	grass.undergrowth_field = grass.get_path_to(brk)
	await _grass_settle(grass)
	var tall: PlantSpecies = grass.rules
	var under_n := 0
	for ch in grass.get_children(true):
		if ch is MultiMeshInstance3D:
			var mm: MultiMesh = ch.multimesh
			for i in mm.instance_count:
				var xf := mm.get_instance_transform(i)
				if xf.basis.x.length_squared() == 0.0:
					continue
				var p := xf.origin
				if Vector2(p.x, p.z).distance_to(c) < 8.0 and (tall == null or tall.get_patch_weight(p) > 0.99) and brk.get_sward_shade_at(p) > 0.8:
					under_n += 1
	seed(2)
	var hits := 0
	for i in 4000:
		var a := randf() * TAU
		var r := sqrt(randf()) * 8.0
		var q := Vector3(c.x + cos(a) * r, 0, c.y + sin(a) * r)
		if (tall == null or tall.get_patch_weight(q) > 0.99) and dm.get_water_depth_at(q) <= 0.0 and brk.get_sward_shade_at(q) > 0.8:
			hits += 1
	var area := PI * 64.0 * hits / 4000.0
	var under_density: float = under_n / maxf(area, 0.01)
	_check("grass thins under bracken stands (undergrowth_field)", hits > 100 and under_density < open_density * 0.2, "%.0f /m2 under, %.0f open, %.1f m2" % [under_density, open_density, area])
	# Their litter lies where the sward has gone, in its own colour; none on open meadow.
	var lit_in := 0.0
	var lit_n := 0
	var lit_out := 0.0
	var lit_col := Color(0, 0, 0)
	for i in 400:
		var q := Vector3(c.x + randf_range(-8.0, 8.0), 0, c.y + randf_range(-8.0, 8.0))
		var l := brk.get_sward_litter_at(q)
		var sh := brk.get_sward_shade_at(q)
		if sh > 0.8:
			lit_in += l.a
			lit_col = l
			lit_n += 1
		elif sh <= 0.0:
			lit_out = maxf(lit_out, l.a)
	lit_in /= maxi(lit_n, 1)
	_check("bracken litter under the stands, none in the open (litter_color)", lit_n > 10 and lit_in > 0.8 and lit_out == 0.0 and absf(lit_col.r - 0.30) < 0.01, "cover %.2f under (%d), %.2f open, colour %s" % [lit_in, lit_n, lit_out, str(lit_col)])
	grass.undergrowth_field = NodePath()
	brk.queue_free()

# --crop --test: tillers placed, in rows along the drill direction, the crop shader in use; then the
# stage set before emergence.
func _crop_checks() -> void:
	# Every tile in range built first (the fields' radius holds hundreds of small tiles).
	await _grass_settle(grass)
	var count := grass.get_blade_count()
	var off_row := 0
	var total := 0
	var nrm := Vector2(-sin(grass.drill_angle), cos(grass.drill_angle))
	for ch in grass.get_children(true):
		if ch is MultiMeshInstance3D and ch.multimesh:
			var mm: MultiMesh = ch.multimesh
			for i in mini(mm.instance_count, 400):
				var o: Vector3 = ch.global_transform * mm.get_instance_transform(i).origin
				var u: float = Vector2(o.x, o.z).dot(nrm) / grass.row_spacing
				# Within 4 cm of its row (seed scatter, the drill's wander and the tillers' spread).
				if absf(u - roundf(u)) * grass.row_spacing > 0.04:
					off_row += 1
				total += 1
	var code: String = grass.get_material().get_shader().code
	print("GRASS_CROP %s stage %.0f tillers=%d sampled=%d off_row=%d" % [crop_name, grass.crop_stage, count, total, off_row])
	if count < 1000:
		fails += 1
		print("GRASS_FAIL crop: too few tillers")
	if not crop_fields and (total == 0 or off_row > total / 20):
		fails += 1
		print("GRASS_FAIL crop: tillers off their rows")
	if not code.contains("crop_look"):
		fails += 1
		print("GRASS_FAIL crop: not the crop shader")
	# The sowing calendar: winter wheat sown 7 Oct is at hard dough by late July, stubble in September.
	var july := GrassField3D.crop_calendar_stage(280, -1, 205)
	var sept := GrassField3D.crop_calendar_stage(280, -1, 250)
	var spring := GrassField3D.crop_calendar_stage(75, -1, 165)
	print("GRASS_CROP calendar winter 24 Jul %.1f, 7 Sep %.1f; spring barley 14 Jun %.1f" % [july, sept, spring])
	if july < 80.0 or july > 92.0 or sept != 99.0 or spring < 50.0 or spring > 65.0:
		fails += 1
		print("GRASS_FAIL crop calendar")
	if crop_fields:
		_field_checks()
	if not crop_fields:
		grass.crop_stage = 5.0
	# Not yet emerged (below BBCH 10): no tillers at all.
	await _grass_settle(grass)
	print("GRASS_CROP stage 5 tillers=%d" % grass.get_blade_count())
	if grass.get_blade_count() != 0 and not crop_fields:
		fails += 1
		print("GRASS_FAIL crop tillers before emergence")
	print("GRASS_RESULT ", "PASS" if fails == 0 else "FAIL (%d)" % fails)
	get_tree().quit(1 if fails > 0 else 0)

# --crop --fields --test: no tillers outside the fields, none in the tramline wheel tracks, headland
# tillers on rows parallel to their edge.
func _field_checks() -> void:
	var f0: Dictionary = grass.fields[0]
	var poly: PackedVector2Array = f0["polygon"]
	var rs: float = grass.row_spacing
	var d := Vector2(cos(f0["drill_angle"]), sin(f0["drill_angle"]))
	var nrm := Vector2(-d.y, d.x)
	var outside := 0
	var in_track := 0
	var body := 0
	var head := 0
	var head_off := 0
	var total := 0
	for ch in grass.get_children(true):
		if not (ch is MultiMeshInstance3D and ch.multimesh):
			continue
		var mm: MultiMesh = ch.multimesh
		for i in range(0, mm.instance_count, 7):
			var o: Vector3 = ch.global_transform * mm.get_instance_transform(i).origin
			var q := Vector2(o.x, o.z)
			total += 1
			var inside := false
			for f in grass.fields:
				if Geometry2D.is_point_in_polygon(q, f["polygon"]):
					inside = true
			if not inside:
				outside += 1
				continue
			if not Geometry2D.is_point_in_polygon(q, poly):
				continue
			var de := 1e9
			for e in poly.size():
				de = minf(de, q.distance_to(Geometry2D.get_closest_point_to_segment(q, poly[e], poly[(e + 1) % poly.size()])))
			var hl: float = f0["headland"]
			var sp: float = f0["tramline_spacing"]
			if de >= hl + 0.1:
				body += 1
				var w := fposmod(q.dot(nrm), sp) - sp * 0.5
				if absf(absf(w) - 0.9) < 0.1:
					in_track += 1
			elif de < hl - 0.5 and de > 0.3:
				head += 1
				var r := fposmod(de / rs, 1.0)
				if absf(r - 0.5) > 0.4:
					head_off += 1
	print("GRASS_FIELDS sampled=%d outside=%d body=%d in_wheel_tracks=%d headland=%d off_row=%d" % [total, outside, body, in_track, head, head_off])
	if total == 0 or outside > 0 or body == 0 or in_track > 0:
		fails += 1
		print("GRASS_FAIL fields: tillers outside the fields or in the tramlines")
	if head == 0 or head_off > head / 4:
		fails += 1
		print("GRASS_FAIL fields: headland rows not parallel to the edge")
	# Hedgerows round the fields (GrassField3D.hedges): segments laid, none standing in a field.
	var hedge_n := grass.get_hedge_segment_count()
	var hedge_in := 0
	var hedge_burnt := 0
	for h in grass.get_children(true):
		if h.name != "Hedges":
			continue
		for ch in h.get_children():
			var mm: MultiMesh = ch.multimesh
			# TreeGenerator's burnt band variants (mesh meta "tree_fire_years") are for VegetationField3D only.
			if mm.mesh and mm.mesh.has_meta("tree_fire_years"):
				hedge_burnt += 1
			for i in mm.instance_count:
				var t: Transform3D = ch.global_transform * mm.get_instance_transform(i)
				var mid := t.origin # Segments are centred on their origin.
				for f in grass.fields:
					if Geometry2D.is_point_in_polygon(Vector2(mid.x, mid.z), f["polygon"]):
						hedge_in += 1
	print("GRASS_HEDGES segments=%d in_fields=%d burnt=%d" % [hedge_n, hedge_in, hedge_burnt])
	if hedge_burnt > 0:
		fails += 1
		print("GRASS_FAIL hedges: a burnt tree variant in an unburnt hedgerow")
	if hedge_n < 40 or hedge_in > 0:
		fails += 1
		print("GRASS_FAIL hedges: too few segments round the fields, or some standing in a field")
	# The meadow keeps out of the fields.
	var meadow := get_node("Meadow") as GrassField3D
	for i in 600:
		meadow.update_at(cam.global_position)
	var m_total := 0
	var m_in := 0
	for ch in meadow.get_children(true):
		if not (ch is MultiMeshInstance3D and ch.multimesh):
			continue
		var mm: MultiMesh = ch.multimesh
		for i in range(0, mm.instance_count, 5):
			var o: Vector3 = ch.global_transform * mm.get_instance_transform(i).origin
			if mm.get_instance_custom_data(i).r <= 0.0:
				continue # GPU fill: rejected candidates are zero records.
			m_total += 1
			for f in grass.fields:
				if Geometry2D.is_point_in_polygon(Vector2(o.x, o.z), f["polygon"]):
					m_in += 1
					break
	print("GRASS_FIELDS meadow blades=%d in_fields=%d" % [m_total, m_in])
	if m_total == 0 or m_in > 0:
		fails += 1
		print("GRASS_FAIL fields: meadow grass inside the fields")

var checks_done := false
func _run_checks() -> void:
	await _checks()
	checks_done = true

func _checks() -> void:
	_season_checks()
	_hay_checks()
	await _grass_settle(grass)
	var count := grass.get_blade_count()
	_check("blades placed", count > 10000, count)
	print("GRASS_STATS blades=%d tiles=%d last_build_ms=%.1f" % [count, grass.get_tile_count(), grass.get_build_time_msec()])
	# Collect blades: near tiles are denser than far ones; none under the pond.
	seed(1)
	var near := 0
	var near_area := 0.0
	var far := 0
	var wet := 0
	var c := Vector2(cam.global_position.x, cam.global_position.z)
	var tall: PlantSpecies = grass.rules
	for ch in grass.get_children(true):
		if ch is MultiMeshInstance3D:
			var mm: MultiMesh = ch.multimesh
			for i in mm.instance_count:
				var xf := mm.get_instance_transform(i)
				if xf.basis.x.length_squared() == 0.0:
					continue # A candidate the GPU fill rejected (zero record).
				var p := xf.origin
				var d := Vector2(p.x, p.z).distance_to(c)
				# Inside the tall patches only (the rest is lawn by design).
				var inside := tall == null or tall.get_patch_weight(p) > 0.99
				if d < 8.0 and inside: near += 1
				elif d > 32.0 and d < 36.0 and inside: far += 1
				if dm.get_water_depth_at(p) > 0.06: wet += 1
	# Area of the near disc inside the patches, sampled.
	var hits := 0
	for i in 4000:
		var a := randf() * TAU
		var r := sqrt(randf()) * 8.0
		var q := Vector3(c.x + cos(a) * r, 0, c.y + sin(a) * r)
		if (tall == null or tall.get_patch_weight(q) > 0.99) and dm.get_water_depth_at(q) <= 0.0: hits += 1
	near_area = PI * 64.0 * hits / 4000.0
	var ring_hits := 0
	for i in 4000:
		var a := randf() * TAU
		var r := sqrt(lerp(32.0 * 32.0, 36.0 * 36.0, randf()))
		var q := Vector3(c.x + cos(a) * r, 0, c.y + sin(a) * r)
		if (tall == null or tall.get_patch_weight(q) > 0.99) and dm.get_water_depth_at(q) <= 0.0: ring_hits += 1
	var ring_area := PI * (36.0 * 36.0 - 32.0 * 32.0) * ring_hits / 4000.0
	var near_density: float = near / max(near_area, 0.01)
	var far_density: float = far / max(ring_area, 0.01)
	_check("near density about %d /m2" % int(grass.density), near_density > grass.density * 0.75 and near_density < grass.density * 1.17, near_density)
	# 32 to 36 m of a 50 m field: the half-density level (full over the inner half of the radius, then a half).
	_check("far ring thinned (LOD)", far_density < near_density * 0.6 and far_density > near_density * 0.3, far_density)
	_check("no grass under water", wet == 0, wet)
	# Rocks (GrassField3D.obstacles): no blade roots inside a boulder, blades right up to its foot.
	var rock := Vector4(c.x + 2.0, 0.0, c.y + 1.0, 0.7)
	grass.obstacles = PackedVector4Array([rock])
	await _grass_settle(grass)
	var r_in := 0
	var r_by := 0
	for ch in grass.get_children(true):
		if ch is MultiMeshInstance3D:
			var mm: MultiMesh = ch.multimesh
			for i in mm.instance_count:
				var xf := mm.get_instance_transform(i)
				if xf.basis.x.length_squared() == 0.0:
					continue
				var d := Vector2(xf.origin.x - rock.x, xf.origin.z - rock.z).length() - rock.w
				if d < 0.019:
					r_in += 1
				elif d < 0.2:
					r_by += 1
	_check("no grass inside a rock, grass up to its foot (obstacles)", r_in == 0 and r_by > 10, [r_in, r_by])
	grass.obstacles = PackedVector4Array()
	await _grass_settle(grass)
	await _mound_check(c)
	_lodging_check(c)
	_snowmelt_check()
	_flood_wash_check()
	# The sward's colour reaches WorldGround.albedo_at (WorldPlantColorProvider): gas over the meadow picks up green.
	var ga: Color = WorldContracts.get_ground().albedo_at(Vector3(c.x, 0, c.y))
	var gfar: Color = grass.get_far_color()
	_check("ground colour: the meadow's sward answers WorldGround.albedo_at in its far colour", ga.a > 0.5 and ga.g > ga.r and absf(ga.g - gfar.g) < 0.02, "%s (far %s)" % [ga, gfar])
	# GPU tile fill (grass.md, stage 3a) against the CPU loop: the same blades but at rule edges.
	if grass.gpu_fill and GrassField3D.is_gpu_fill_available():
		await _fill_compare(grass, "tall grass")
		if under:
			await _fill_compare(under, "undercoat")
	if under:
		var un := 0
		var uwet := 0
		for ch in under.get_children(true):
			if ch is MultiMeshInstance3D:
				var mm: MultiMesh = ch.multimesh
				for i in mm.instance_count:
					var p := mm.get_instance_transform(i).origin
					if Vector2(p.x, p.z).distance_to(c) < 3.0: un += 1
					if dm.get_water_depth_at(p) > 0.06: uwet += 1
		_check("undercoat about 640 /m2 near", un / (PI * 9.0) > 480.0 and un / (PI * 9.0) < 720.0, un / (PI * 9.0))
		_check("no undercoat under water", uwet == 0, uwet)
		# Clover grows between the tall patches: the complement.
		var in_tall := 0
		var clover := cover.get_placements(3)
		for q in clover:
			if tall.get_patch_weight(q) > 0.9: in_tall += 1
		_check("clover between the tall patches", clover.size() > 1000 and in_tall < clover.size() * 0.02, "%d of %d" % [in_tall, clover.size()])
		_check("flowers placed", cover.get_placements(0).size() > 500, cover.get_placements(0).size())
	await _sward_shade_check(c, near_density)
	# A setting changes (rebuild): the old tiles stay drawn until their successors are built,
	# nearest first, so the field never empties; time the first frame's work.
	var tiles_before := grass.get_tile_count()
	grass.rebuild()
	var tr0 := Time.get_ticks_usec()
	grass.update_at(cam.global_position)
	var first_ms := (Time.get_ticks_usec() - tr0) / 1000.0
	print("GRASS_REBUILD tiles_before=%d tiles_after_first_frame=%d first_frame_ms=%.1f" % [tiles_before, grass.get_tile_count(), first_ms])
	_check("rebuild keeps the field drawn", grass.get_tile_count() >= tiles_before, [tiles_before, grass.get_tile_count()])
	# Same camera, same field.
	await _grass_settle(grass)
	_check("deterministic", grass.get_blade_count() == count, grass.get_blade_count())
	# The camera moves: tiles follow without rebuilding everything.
	grass.update_at(cam.global_position + Vector3(30, 0, 0))
	print("GRASS_MOVE tiles=%d build_ms=%.1f" % [grass.get_tile_count(), grass.get_build_time_msec()])
	grass.update_at(cam.global_position)
	_far_ring_checks()
	if cover:
		# Far distance: every ranged plant carries its rank (0..1) and its species' range for the
		# shader's thinning (whole metres; the fraction is the light it grew in), and the tile is
		# cut just past that range.
		var ranged := 0
		var bad := 0
		for ch in cover.get_children(true):
			if ch is MultiMeshInstance3D:
				var mm: MultiMesh = ch.multimesh
				for i in mm.instance_count:
					# Slotted draw blocks pad with hidden records (zero basis, VegetationField3D); they carry nothing.
					if mm.get_instance_transform(i).basis.determinant() == 0.0:
						continue
					var cd := mm.get_instance_custom_data(i)
					var sp: PlantSpecies = cover.biome.species[int(cd.a)]
					if sp.visibility_range > 0.0:
						ranged += 1
						# The range a species is drawn to (its pixel reach for small ones, VegetationField3D.detail_reach);
						# a cell ends past it by up to its own width (0.75 of a tile cut in cells).
						var rng := cover.get_species_range(int(cd.a))
						# A draw block (VegetationField3D.draw_block_size, names "..._b<x>_<z>") ends past it by its own width.
						var span: float = cover.tile_size
						if "_b" in String(ch.name):
							span = maxf(1.0, roundf(cover.draw_block_size / cover.tile_size)) * cover.tile_size
							if "_bp" in String(ch.name):
								span *= 4.0 # a parent of sparse blocks (VegetationField3D DRAW_BLOCK_FAN)
						if cd.r < 0.0 or cd.r > 1.0 or absf(floorf(cd.g) - floorf(rng)) > 1e-3 or ch.visibility_range_end < rng * 1.05 - 1e-3 or ch.visibility_range_end > rng * 1.05 + 0.75 * span + 1e-3:
							bad += 1
		_check("plants carry rank and range for thinning", ranged > 1000 and bad == 0, "%d ranged, %d bad" % [ranged, bad])
	await _path_checks()
	await _burn_checks()
	await _burn_plants_check()
	await _radius_zero_check()


# A burn arriving after the plants were placed (a scar dropped in at run time, as the landscape bench does before its
# pedestal shot, or a fire's front): the field follows WorldFire.burn_changed by itself, within a few frames, and the
# plants on the scar thin and come back small (PlantSpecies.burn_recovery: a tenth of their size on a fresh burn).
func _burn_plants_check() -> void:
	if cover == null or cover.streaming:
		return
	var c := cam.global_position
	var fwd := -cam.global_transform.basis.z
	fwd.y = 0.0
	var centre := c + fwd.normalized() * 8.0
	var before := _cover_tally(centre, 5.0)
	var scar := WorldBurnScar3D.new()
	add_child(scar)
	scar.size = Vector2(12, 12)
	scar.age_years = 0.4
	scar.global_position = Vector3(centre.x, 0.0, centre.z)
	var waited := 0
	while waited < 120:
		await get_tree().process_frame
		waited += 1
		if waited >= 3 and cover.get_stream_pending() == 0 and _cover_tally(centre, 5.0)[0] != before[0]:
			break
	var after := _cover_tally(centre, 5.0)
	scar.queue_free()
	_check("plants follow a burn placed after they were built: fewer and smaller on the scar within a few frames", before[0] > 20 and after[0] < before[0] and after[1] < before[1] * 0.6 and waited < 60, [before, after, waited])

# Plants of the cover field within r of a point: [count, mean height scale].
func _cover_tally(centre: Vector3, r: float) -> Array:
	var n := 0
	var hs := 0.0
	for ch in cover.find_children("*", "MultiMeshInstance3D", true, false):
		var mm: MultiMesh = (ch as MultiMeshInstance3D).multimesh
		if mm == null:
			continue
		var x := (ch as Node3D).global_transform
		for i in mm.visible_instance_count if mm.visible_instance_count >= 0 else mm.instance_count:
			var t := x * mm.get_instance_transform(i)
			if Vector2(t.origin.x - centre.x, t.origin.z - centre.z).length() < r:
				n += 1
				hs += t.basis.get_scale().y
	return [n, hs / maxf(n, 1)]

# Burnt ground (GrassField3D.burn_recovery, WorldFire.burn_age_at): two 8 m scars 6 m in front of the
# camera, a fortnight and a year old, against the same ground unburnt. The sward is gone on the fresh
# one and about half back, shorter, on the older one (smoothstep over 2 years), on the GPU and CPU fill.
func _burn_checks() -> void:
	var c := cam.global_position
	var fwd := -cam.global_transform.basis.z
	fwd.y = 0.0
	fwd = fwd.normalized()
	var side := Vector3(-fwd.z, 0.0, fwd.x)
	var mid := c + fwd * 6.0
	var ages := [0.04, 1.0]
	var centres := [mid - side * 5.0, mid + side * 5.0]
	for gpu in [true, false]:
		grass.gpu_fill = gpu
		var before := await _burn_count(c, centres)
		var scars := []
		for k in 2:
			var scar := WorldBurnScar3D.new()
			scar.age_years = ages[k]
			scar.size = Vector2(8, 8)
			scar.position = Vector3(centres[k].x, 0.0, centres[k].z)
			add_child(scar)
			scars.append(scar)
		var after := await _burn_count(c, centres)
		for scar in scars:
			scar.free()
		var share := float(after[0][1]) / maxf(before[0][1], 1)
		var hr: float = (after[1][1] / maxf(after[0][1], 1)) / maxf(before[1][1] / maxf(before[0][1], 1), 1e-6)
		var res := [before[0], after[0], snappedf(share, 0.01), snappedf(hr, 0.01)]
		_check("burnt ground (%s fill): sward gone on a fresh burn, about half back and shorter at a year" % ("GPU" if gpu else "CPU"), before[0][0] > 20 and after[0][0] * 20 <= before[0][0] and share > 0.3 and share < 0.75 and hr < 0.95, res)
	grass.gpu_fill = true
	await _burn_count(c, centres)
	# A fire burning ground after the grass was built (no rebuild): the scar's report (WorldFire.burn_changed)
	# alone thins the tiles over it, and only those; then it ages to a year.
	var far_tiles := grass.get_tile_count()
	var scar := WorldBurnScar3D.new()
	scar.age_years = 0.04
	scar.size = Vector2(8, 8)
	scar.position = Vector3(centres[0].x, 0.0, centres[0].z)
	add_child(scar)
	var live := []
	for step in 2:
		var t0 := Time.get_ticks_msec()
		while Time.get_ticks_msec() - t0 < 600:
			OS.delay_msec(50)
		await _grass_settle(grass)
		live.append(_burn_tally(centres[0]))
		scar.age_years = 1.0
	scar.free()
	var t1 := Time.get_ticks_msec()
	while Time.get_ticks_msec() - t1 < 600:
		OS.delay_msec(50)
	await _grass_settle(grass)
	var back := _burn_tally(centres[0])
	_check("burnt ground follows a live fire without a rebuild (burn_changed): gone, then half back, then whole", live[0] * 20 <= back and back > 20 and float(live[1]) / back > 0.3 and float(live[1]) / back < 0.75 and grass.get_tile_count() >= far_tiles, [live, back, far_tiles, grass.get_tile_count()])

func _burn_tally(centre: Vector3) -> int:
	var n := 0
	for ch in grass.get_children(true):
		if ch is MultiMeshInstance3D:
			var mm: MultiMesh = ch.multimesh
			var buf := RenderingServer.multimesh_get_buffer(mm.get_rid())
			for i in mm.instance_count:
				var b := i * 16
				if buf[b] == 0.0 and buf[b + 2] == 0.0:
					continue
				if absf(buf[b + 3] - centre.x) < 1.5 and absf(buf[b + 11] - centre.z) < 1.5:
					n += 1
	return n

class FloodMarkStub extends WorldWater:
	var peak := 0.0
	var days := 10.0
	func _height_at(_p: Vector3) -> float:
		return -INF
	func _high_water_at(_p: Vector3) -> Vector4:
		return Vector4(peak, days, 1.0, 0.0)

# GrassField3D.flood_wash: under the last flood's mark (WorldWater.high_water_at, a script stub here) the blades lie
# combed flat downstream and silted, none above it; the shader gets the mark's map, and loses it with the flood.
func _flood_wash_check() -> void:
	var g0 := height(0.0, 0.0)
	var stub := FloodMarkStub.new()
	stub.peak = g0 + 0.3
	WorldContracts.add_water_stub(stub)
	var under: Vector3 = grass.get_flood_wash_at(Vector3(0, g0, 0))
	var above: Vector3 = grass.get_flood_wash_at(Vector3(0, g0 + 0.5, 0))
	grass.update_flood_map(cam.global_position)
	var rect: Vector4 = grass.get_material().get_shader_parameter("flood_rect")
	WorldContracts.clear_overrides()
	grass.update_flood_map(cam.global_position)
	var gone: Vector4 = grass.get_material().get_shader_parameter("flood_rect")
	_check("flood wash: combed and silted under the mark, not above; the map follows the flood", under.x > 0.8 and under.y > 0.9 and above.z < 0.0 and rect.z > 0.0 and gone.z == 0.0, [under, above, rect, gone])

class SeedWindWeather extends WorldWeather:
	var src: WeatherMap3D
	var ground: Callable
	var gust := 1.0
	func _wind_at(_p: Vector3, h: float) -> Vector3:
		return gust * Vector3(10, 0, 2.5) * clampf(log(maxf(h, 0.05) / 0.03) / log(10.0 / 0.03), 0.2, 1.0)
	func _surface_wetness_at(_p: Vector3) -> float:
		return 0.0
	func _rainfall_at(_p: Vector3) -> float:
		return 0.0
	func _ground_height_at(p: Vector3) -> float:
		return ground.call(p.x, p.z)
	func _season_at(_p: Vector3, _d: int) -> Dictionary:
		return src.get_season()

# River scout: a PhysXRiver3D along the valley's channel (5 m³/s; the median annual flood x6 on day 110).
func _add_river() -> void:
	var r := PhysXRiver3D.new()
	r.name = "River"
	var c := Curve3D.new()
	var z := -SIZE * 0.5 + 2.0
	while z <= SIZE * 0.5 - 2.0:
		c.add_point(Vector3(river_x(z), height(river_x(z), z) + 0.5, z))
		z += 6.0
	r.curve = c
	r.discharge = 5.0
	r.step_length = 2.0
	r.rain_response = false
	add_child(r)
	river_node = r
	_river_settle.call_deferred()

func _river_settle() -> void:
	for i in 4:
		await get_tree().physics_frame
	river_node.rebuild()
	if river_plants:
		# The channel's sections exist now: the map takes the river's water and the plants place again.
		for i in 2:
			await get_tree().physics_frame
		dm.bake()

# Where the mark lies across the floodplain at the view's section, the wrack placed against it, and the eye on the
# bank above it looking back over the strand line to the river.
func _river_wrack_report() -> void:
	var water := WorldContracts.get_water()
	var z0 := 6.0
	var surf: float = river_node.sample_height(Vector3(river_x(z0), 0.0, z0))
	var hw: Vector4 = water.high_water_at(Vector3(river_x(z0), 0.0, z0))
	var mark_x := river_x(z0)
	for i in 400:
		var x := river_x(z0) + i * 0.05
		if height(x, z0) > hw.x:
			mark_x = x
			break
	print("GRASS_RIVER surface %.2f mark %.2f (%.2f m over, %.0f days, flow %.2f,%.2f) mark %.1f m from the centre line" % [surf, hw.x, hw.x - surf, hw.y, hw.z, hw.w, mark_x - river_x(z0)])
	for k in [0, 1]:
		var pl: PackedVector3Array = cover.get_placements(k)
		var dmin := 99.0
		var dmax := -99.0
		for q in pl:
			var m: Vector4 = water.high_water_at(q)
			var d := height(q.x, q.z) - m.x
			dmin = minf(dmin, d)
			dmax = maxf(dmax, d)
		var zs := Vector2(99, -99)
		for q in pl:
			zs = Vector2(minf(zs.x, q.z), maxf(zs.y, q.z))
		print("GRASS_WRACK %d placed, ground minus peak %.2f..%.2f m, z %.1f..%.1f" % [pl.size(), dmin, dmax, zs.x, zs.y])
	if river_plants:
		# The pond plants along the river: how fast the water is where each one stands (WorldWater.flow_at).
		for sp in wet_sp:
			var k: int = cover.biome.species.find(sp)
			var pl: PackedVector3Array = cover.get_placements(k)
			var bins := [0, 0, 0, 0] # m/s: under 0.1, 0.1..0.3, 0.3..0.7, over 0.7
			var vmax := 0.0
			for q in pl:
				var f: Vector3 = water.flow_at(Vector3(q.x, height(q.x, q.z), q.z))
				var v := Vector2(f.x, f.z).length()
				vmax = maxf(vmax, v)
				bins[0 if v < 0.1 else (1 if v < 0.3 else (2 if v < 0.7 else 3))] += 1
			print("GRASS_RIVER_PLANTS %s: %d placed, current <0.1 %d, 0.1-0.3 %d, 0.3-0.7 %d, >0.7 %d m/s, max %.2f" % [sp.meshes[0].resource_name if sp.meshes.size() > 0 else str(k), pl.size(), bins[0], bins[1], bins[2], bins[3], vmax])
		var cx := river_x(z0)
		var line := ""
		for i in range(-12, 13):
			var f: Vector3 = water.flow_at(Vector3(cx + i * 0.5, height(cx + i * 0.5, z0), z0))
			line += "%.2f " % Vector2(f.x, f.z).length()
		print("GRASS_RIVER_SECTION current across the channel at z %.0f, every 0.5 m: %s" % [z0, line])
	var back := Vector2(mark_x + 2.2, z0 + 2.0)
	cam.position = Vector3(back.x, height(back.x, back.y) + 1.6, back.y)
	cam.look_at(Vector3(mark_x - 0.6, hw.x - 0.1, z0 - 1.5))
	if OS.get_environment("GRASS_RIVER_TOP") == "1": # Debug: straight down on the mark from 4 m.
		cam.position = Vector3(mark_x, hw.x + 4.0, z0)
		cam.look_at(Vector3(mark_x, hw.x, z0 - 0.01))
	print("GRASS_RIVER_CAM %s" % cam.global_position)
	grass.update_flood_map(cam.global_position)

# --pollen-cloud: a meadow in flower in a dry 10 m/s wind (relative humidity 40%): PollenCloud3D sheds from the sward
# round the camera into its Flow grid, which runs for the frames before the capture (--frames).
class PollenWindWeather extends SeedWindWeather:
	func _air_humidity_at(_p: Vector3) -> float:
		return 0.4

func _pollen_cloud_view() -> void:
	var w := PollenWindWeather.new()
	w.src = season_map
	w.ground = height
	WorldContracts.set_weather(w)
	var pc := PollenCloud3D.new()
	pc.name = "PollenCloud"
	pc.min_optical_depth = 0.0 # the sward alone is too thin to see: run its grid all the same
	add_child(pc)
	pc.update_sources()
	print("GRASS_POLLEN release %.2f grass sources %d conifer %d flow %s" % [pc.get_release(), pc.get_grass_sources(), pc.get_conifer_sources(), str(pc.has_flow())])

# --seed-down: thistledown in a dry 10 m/s wind (log profile over short grass), the camera beside the thistle in seed
# nearest the default view, looking downwind; 20 s of release first.
func _seed_down_view() -> void:
	var w := SeedWindWeather.new()
	w.src = season_map
	w.ground = height
	WorldContracts.set_weather(w)
	var ti := -1
	for i in cover.biome.species.size():
		if cover.biome.species[i].get_meta("plant_preset", -1) == PlantGenerator.PRESET_THISTLE:
			ti = i
	var best := Vector3(0, 0, 0)
	var bd := 1e9
	for q in cover.get_placements(ti):
		var d := q.distance_to(cam.global_position)
		if d > 3.0 and d < bd:
			bd = d
			best = q
	var sd := SeedDown3D.new()
	sd.name = "SeedDown"
	add_child(sd)
	# Across the wind, a little behind the head, so the down streams off it across the frame.
	# Downwind of the head and a little to the side, looking back up the plume towards it.
	var top := best + Vector3(0, 0.9, 0)
	cam.global_position = top + Vector3(2.2, 0.1, 1.2)
	cam.look_at(top + Vector3(0.0, -0.1, 0.0))
	cam.fov = 55.0
	sd.release_rate = 4.0 # A gusty peak afternoon: ripe heads emptying fast.
	print("GRASS_SEED_SHARE thistle in seed %.2f" % PlantGenerator.get_bloom_shares(PlantGenerator.PRESET_THISTLE, season_map.get_season()).z)
	sd.refresh_sources()
	sd.advance(6.0, true)
	sd.still_shot = true # The still holds this moment.
	var near := 0
	for q in sd.get_seed_states():
		if Vector3(q.x, q.y, q.z).distance_to(cam.global_position) < 4.0 and q.w < 0.0:
			near += 1
	if OS.get_environment("GRASS_SEED_BURST") == "1":
		(WorldContracts.get_weather() as SeedWindWeather).gust = 0.0
		sd.release_at(cam.global_position + (-cam.global_transform.basis.z) * 1.2, SeedDown3D.KIND_THISTLE, 30)
	print("GRASS_SEED_NEAR aloft within 4 m: %d" % near)
	print("GRASS_SEED_DOWN heads=%d released=%d aloft=%d lying=%d" % [sd.get_source_count(), sd.get_released_count(), sd.get_aloft_count(), sd.get_lying_count()])

func _snowmelt_check() -> void:
	# GrassField3D.snowmelt: a snowy winter (January -6 C, 1100 mm) lies to about day 120 at the meadow; the sward is
	# matted just after the melt and has stood up again by late summer. Read through WorldContracts.weather().
	var wm := WeatherMap3D.new()
	var rs := ClimateRecipe.new()
	rs.temperature_january = -6.0
	rs.temperature_july = 18.0
	rs.precipitation = 1100.0
	wm.climate = rs
	add_child(wm)
	var p := Vector3(0, height(0.0, 0.0), 0)
	var under: Vector3 = grass.get_snowmelt_at(p, 100)
	var fresh: Vector3 = grass.get_snowmelt_at(p, 130)
	var late: Vector3 = grass.get_snowmelt_at(p, 200)
	wm.free()
	_check("snowmelt: under snow on day 100, matted after a long lie on day 130, upright by day 200", under.y < 0.0 and under.x > 60.0 and fresh.x > 60.0 and fresh.y >= 0.0 and fresh.z > 0.5 and late.z == 0.0, [under, fresh, late])


# radius 0 draws no blades: no near tiles, far rings or shell (a field kept for its rules or ground tint only).
func _radius_zero_check() -> void:
	var c := cam.global_position
	var r0: float = grass.radius
	grass.radius = 0.0
	await _grass_settle(grass)
	var res := [grass.get_tile_count(), grass.get_ring_tile_count(), grass.get_shell_tile_count()]
	grass.radius = r0
	await _grass_settle(grass)
	res.append(grass.get_tile_count())
	_check("radius 0: no blades drawn (tiles, rings, shell), back with its radius", res[0] == 0 and res[1] == 0 and res[2] == 0 and res[3] > 0, res)

# Blades and their summed heights in the middle 3 m of each burn scar's square, after a rebuild.
func _burn_count(c: Vector3, centres: Array) -> Array:
	grass.rebuild()
	await _grass_settle(grass)
	var n := []
	var h := []
	for k in centres.size():
		n.append(0)
		h.append(0.0)
	for ch in grass.get_children(true):
		if ch is MultiMeshInstance3D:
			var mm: MultiMesh = ch.multimesh
			var buf := RenderingServer.multimesh_get_buffer(mm.get_rid())
			for i in mm.instance_count:
				var b := i * 16
				if buf[b] == 0.0 and buf[b + 2] == 0.0:
					continue
				for k in centres.size():
					if absf(buf[b + 3] - centres[k].x) < 1.5 and absf(buf[b + 11] - centres[k].z) < 1.5:
						n[k] += 1
						h[k] += buf[b + 12]
	return [n, h]

# Worn paths (GrassField3D.paths): a busy path across the sward 5 m in front of the camera thins
# the blades on its trodden line and shortens the ones left, the same on the GPU and the CPU fill.
func _path_checks() -> void:
	var c := cam.global_position
	var fwd := -cam.global_transform.basis.z
	fwd.y = 0.0
	fwd = fwd.normalized()
	var mid := c + fwd * 5.0
	var side := Vector3(-fwd.z, 0.0, fwd.x)
	grass.paths = [{"points": PackedVector3Array([mid - side * 20.0, mid + side * 20.0]), "width": 1.5, "passes": 1500.0}]
	for gpu in [true, false]:
		grass.gpu_fill = gpu
		await _grass_settle(grass)
		var on := [0, 0.0]
		var off := [0, 0.0]
		for ch in grass.get_children(true):
			if ch is MultiMeshInstance3D:
				var mm: MultiMesh = ch.multimesh
				var buf := RenderingServer.multimesh_get_buffer(mm.get_rid())
				for i in mm.instance_count:
					var b := i * 16
					if buf[b] == 0.0 and buf[b + 2] == 0.0:
						continue
					var p := Vector3(buf[b + 3], 0.0, buf[b + 11])
					var along := (p - mid).dot(side)
					if absf(along) > 8.0:
						continue
					var across := absf((p - mid).dot(fwd))
					if across < 0.25:
						on[0] += 1
						on[1] += buf[b + 12]
					elif across > 2.0 and across < 2.5:
						off[0] += 1
						off[1] += buf[b + 12]
		var h_on: float = on[1] / maxf(on[0], 1)
		var h_off: float = off[1] / maxf(off[0], 1)
		_check("worn path (%s fill): blades thinned on the trodden line and shorter there" % ("GPU" if gpu else "CPU"), on[0] * 3 < off[0] and off[0] > 50 and (on[0] == 0 or h_on < h_off * 0.8), [on[0], off[0], snappedf(h_on, 0.001), snappedf(h_off, 0.001)])
	grass.gpu_fill = true
	grass.paths = []
	await _grass_settle(grass)

func _place(node: Node3D, x: float, z: float, lift: float) -> void:
	node.global_position = Vector3(x, height(x, z) + lift, z)

# The ball rolls across in front of the camera; the walker crosses the other way, in strides.
func _move(dt: float) -> void:
	t += dt
	var u := t * 1.6
	_place(ball, -6.0 + u, 9.0 + 2.0 * sin(u * 0.25), BALL_R)
	ball.rotation.z = -u / BALL_R
	var s := t * 1.3
	_place(walker, 6.0 - s, 12.5, 0.0)

var cart: Node3D

func _trample_checks(dt: float) -> bool:
	# Ball parked on the ground at P: flat under it, bent away at its rim, untouched 3 m away.
	var p := Vector3(2.0, 0.0, 12.0)
	phase_t += dt
	if phase == 0:
		_place(ball, p.x, p.z, BALL_R)
		phase = 1
		phase_t = 0.0
	elif phase == 1 and phase_t > 0.1:
		var centre := grass.get_trample_at(p).length()
		var rim := grass.get_trample_at(p + Vector3(BALL_R * 0.9, 0, 0))
		var far := grass.get_trample_at(p + Vector3(3, 0, 0)).length()
		_check("pressed flat under the ball", centre > 0.95, centre)
		_check("rim bent away from the ball", rim.x > 0.5 and abs(rim.y) < 0.2, rim)
		_check("untouched 3 m away", far == 0.0, far)
		ball.position.y += 20.0
		phase = 2
		phase_t = 0.0
	elif phase == 2 and phase_t > 2.0:
		# Half-life 0.5 s: after 2 s about 1/16 remains.
		var left := grass.get_trample_at(p).length()
		# Also shows a ball held above the grass does not press it.
		_check("springs back (half-life 0.5 s), none from the air", left < 0.12, left)
		# A cart from its real collision shapes (WorldContracts::contact_spheres): a box chassis riding over the
		# grass and two tyres (lying cylinders) on the ground 1.6 m apart. Only the tyres press, each its narrow tread.
		cart = Node3D.new()
		cart.name = "Cart"
		cart.add_to_group("grass_trample")
		var chassis := CollisionShape3D.new()
		var cb := BoxShape3D.new()
		cb.size = Vector3(1.8, 0.3, 2.4)
		chassis.shape = cb
		chassis.position = Vector3(0, 1.6, 0)
		cart.add_child(chassis)
		for sx in [-0.8, 0.8]:
			var wh := CollisionShape3D.new()
			var cy := CylinderShape3D.new()
			cy.radius = 0.35
			cy.height = 0.2
			wh.shape = cy
			wh.rotation = Vector3(0, 0, PI * 0.5)
			wh.position = Vector3(sx, 0.35, 0)
			cart.add_child(wh)
		add_child(cart)
		var q := p + Vector3(0, 0, 4) # (clear of the ball's spot, still springing back)
		cart.global_position = Vector3(q.x, height(q.x, q.z), q.z)
		phase = 3
		phase_t = 0.0
	elif phase == 3 and phase_t > 0.1:
		var q := p + Vector3(0, 0, 4)
		var tyre := grass.get_trample_at(q + Vector3(0.8, 0, 0)).length()
		var between := grass.get_trample_at(q).length()
		var beside := grass.get_trample_at(q + Vector3(1.4, 0, 0)).length()
		_check("a cart presses under its tyres only, not under its chassis or beside the tread", tyre > 0.9 and between < 0.05 and beside < 0.2, [tyre, between, beside])
		cart.queue_free()
		return true
	return false

# Mean linear colour of the screen rows between 12 and 18 m ahead, right part of the width (no pond).
func _region_mean() -> Color:
	var img := get_viewport().get_texture().get_image()
	var fwd := -cam.global_transform.basis.z
	fwd.y = 0.0
	fwd = fwd.normalized()
	var rows := []
	for d in [12.0, 18.0]:
		var q: Vector3 = cam.global_position + fwd * d
		q.y = height(q.x, q.z)
		rows.append(int(cam.unproject_position(q).y))
	var sum := Color(0, 0, 0)
	var cnt := 0
	for y in range(mini(rows[0], rows[1]), maxi(rows[0], rows[1]) + 1):
		for x in range(img.get_width() * 11 / 20, img.get_width() * 19 / 20):
			var c := img.get_pixel(x, y).srgb_to_linear()
			sum += c
			cnt += 1
	print("GRASS_FAR_ROWS ", rows)
	return sum / maxf(cnt, 1)

var _prims_last: Array[Vector3i] = [] # The last four frames' shadow primitives, shadow draws and camera primitives.


func _count_prims() -> void:
	var svp := get_viewport()
	_prims_last.append(Vector3i(svp.get_render_info(Viewport.RENDER_INFO_TYPE_SHADOW, Viewport.RENDER_INFO_PRIMITIVES_IN_FRAME), svp.get_render_info(Viewport.RENDER_INFO_TYPE_SHADOW, Viewport.RENDER_INFO_DRAW_CALLS_IN_FRAME), svp.get_render_info(Viewport.RENDER_INFO_TYPE_VISIBLE, Viewport.RENDER_INFO_PRIMITIVES_IN_FRAME)))
	if _prims_last.size() > 4:
		_prims_last.pop_front()


func _process(dt: float) -> void:
	_count_prims()
	n += 1
	if _t_phase == 0 and (n <= 3 or n % 10 == 0):
		_t("frame")
	if OS.get_environment("GRASS_MEM_EVERY") != "" and n % int(OS.get_environment("GRASS_MEM_EVERY")) == 0:
		# Memory and the path tracer's upkeep through the run (issue 430 hunts).
		var vp0 := get_viewport()
		print("GRASS_MEM_AT n=%d static_mb=%.0f video_mb=%.0f buffers_mb=%.0f textures_mb=%.0f blas_builds=%d blas_refits=%d tris_built=%d tris_refit=%d captured_vertices=%d scratch_kb=%d arena_kb=%d held=%d" % [n, Performance.get_monitor(Performance.MEMORY_STATIC) / 1048576.0, Performance.get_monitor(Performance.RENDER_VIDEO_MEM_USED) / 1048576.0, Performance.get_monitor(Performance.RENDER_BUFFER_MEM_USED) / 1048576.0, Performance.get_monitor(Performance.RENDER_TEXTURE_MEM_USED) / 1048576.0,
				vp0.get_render_info(Viewport.RENDER_INFO_TYPE_VISIBLE, Viewport.RENDER_INFO_RT_BLAS_BUILDS), vp0.get_render_info(Viewport.RENDER_INFO_TYPE_VISIBLE, Viewport.RENDER_INFO_RT_BLAS_REFITS), vp0.get_render_info(Viewport.RENDER_INFO_TYPE_VISIBLE, Viewport.RENDER_INFO_RT_TRIANGLES_BUILT), vp0.get_render_info(Viewport.RENDER_INFO_TYPE_VISIBLE, Viewport.RENDER_INFO_RT_TRIANGLES_REFIT), vp0.get_render_info(Viewport.RENDER_INFO_TYPE_VISIBLE, Viewport.RENDER_INFO_RT_CAPTURED_VERTICES), vp0.get_render_info(Viewport.RENDER_INFO_TYPE_VISIBLE, Viewport.RENDER_INFO_RT_SCRATCH_SIZE_KB), vp0.get_render_info(Viewport.RENDER_INFO_TYPE_VISIBLE, Viewport.RENDER_INFO_RT_CAPTURE_ARENA_SIZE_KB), vp0.get_render_info(Viewport.RENDER_INFO_TYPE_VISIBLE, Viewport.RENDER_INFO_RT_DYNAMIC_HELD)])
	if crop_name != "" and OS.get_environment("CROP_FAR_ONLY") == "1":
		# Calibration: the fields' far canopy everywhere, no tillers, to match against them.
		grass.visible = false
		var e := cam.global_position
		RenderingServer.global_shader_parameter_set("crop_ground_fade", Vector4(e.x, e.z, e.y, -1))
	if crop_fields and n == 4 and not test:
		# Every crop and meadow tile in range at once, as a player arriving would see them after a
		# few seconds (the fields' radius holds thousands of small tiles).
		for i in 800:
			grass.update_at(cam.global_position)
			(get_node("Meadow") as GrassField3D).update_at(cam.global_position)
	if ruts_worn and n == 6:
		# A worn-in track instead (mud round 14.2): two wheel lines 1.6 m apart, no ruts pressed, worn by 60 wheel
		# passes nearest the eye down to 2 passes 6 m away.
		for side in [0.2, 1.8]:
			for k in 14:
				var z := 16.0 - k * 0.45
				var x: float = side - 0.08 * k
				ruts_ground.add_wear(Vector3(x, 0, z), Vector2(0.3, 0.5), 0.17, 60.0 * pow(2.0 / 60.0, k / 13.0))
	elif ruts_view and n == 6:
		# A pair of tyre ruts 1.6 m apart running away from the eye, 8 cm deep.
		for side in [0.2, 1.8]:
			for k in 12:
				var z := 16.0 - k * 0.45
				var x: float = side - 0.08 * k
				ruts_ground.press_box(Vector3(x, 0, z), Vector2(0.32, 0.5), 0.17, height(x, z) - 0.08, 0.0)
		if ruts_mud:
			# Thrown clay along both sides of the left rut (a spray's clods, no print), thinning outwards; muddy water
			# splashed out along the right one.
			for k in 14:
				var z := 16.0 - k * 0.42
				for o in [-0.45, -0.75, 0.45, 0.75]:
					var x: float = 0.2 - 0.08 * k + o
					ruts_ground.track_mud(Vector3(x, height(x, z), z), 0.25, 0.0004 if absf(o) < 0.6 else 0.00015, 1.0, Vector4())
				for o in [-0.5, 0.5]:
					var x: float = 1.8 - 0.08 * k + o
					ruts_ground.add_water(Vector3(x, height(x, z), z), 0.3, 0.0006, 60.0)
		# A light pass 6 mm deep to the right: the sward pressed flat, not torn.
		for k in 12:
			var z := 16.0 - k * 0.45
			var x: float = 3.4 - 0.08 * k
			ruts_ground.press_box(Vector3(x, 0, z), Vector2(0.32, 0.5), 0.17, height(x, z) - 0.006, 0.0)
	if ruts_aged > 0.0 and n == 14:
		# Left: the node goes (it keeps its ruts as it leaves), and a new one over the same ground reads them back
		# after the time away, scaled to weeks.
		var cfg := ruts_ground
		var next := GroundSurface3D.new()
		for prop in ["follow_target", "ground_type", "moisture", "keep_ruts", "ruts_path", "wind_ripples", "desiccation_cracks", "world_puddles"]:
			next.set(prop, cfg.get(prop))
		cfg.queue_free()
		await get_tree().create_timer(3.0).timeout
		next.ruts_time_scale = ruts_aged
		next.ruts_away_rain = 0.0 # the hollows kept as they were: only the sward grows back over them
		next.name = "RutsBack"
		add_child(next)
		ruts_ground = next
	if ruts_view and n == 40:
		for q in [Vector3(-0.15, 0, 14.0), Vector3(3.05, 0, 14.0), Vector3(0.3, 0, 14.0), Vector3(1.95, 0, 14.0)]:
			print("GRASS_RUT_LATE ", [q, ruts_ground.get_dent_at(q), ruts_ground.get_regrown_at(q), ruts_ground.get_plant_mud_at(q)])
	if ruts_view and n == 12:
		for q in [Vector3(-0.15, 0, 14.0), Vector3(3.05, 0, 14.0)]:
			print("GRASS_RUT ", [q, ruts_ground.get_dent_at(q), ruts_ground.get_rim_at(q), ruts_ground.get_fresh_at(q), ruts_ground.get_standing_water_at(q), ruts_ground.get_tracked_mud_at(q)])
	if n == 2:
		dm.bake()
		if has_node("GroundMap"):
			(get_node("GroundMap") as TerrainDataMap3D).bake()
		if steep:
			print("GRASS_STEEP map height at z 4, 14: ", dm.get_height_at(Vector3(2, 0, 4)), " ", dm.get_height_at(Vector3(2, 0, 14)), " (ground ", height(2, 4), " ", height(2, 14), ")")
		if rocks > 0 and not forest:
			_place_rocks()
		if cover and far_grass > 0:
			# The whole 640 m map at once is too many cells: streamed round the eye instead.
			cover.stream_radius = 80.0
			cover.stream_target = cover.get_path_to(cam)
			if OS.get_environment("GRASS_FAR_REACH") != "":
				cover.far_reach = float(OS.get_environment("GRASS_FAR_REACH")) # GRASS_FAR_REACH=1: the plants fade at their range
			if OS.get_environment("GRASS_FAR_SHELL") == "0":
				cover.far_shell = false # GRASS_FAR_SHELL=0: no far columns for the taller plants
			cover.far_shell_clumps = OS.get_environment("GRASS_FAR_CLUMPS") != "0" # GRASS_FAR_CLUMPS=0: the far shell as an even mass
			cover.streaming = true
		elif cover:
			cover.populate()
			var counts := []
			for i in cover.biome.species.size():
				counts.append(cover.get_placements(i).size())
			if river:
				_river_wrack_report()
			elif flood.x >= 0.0:
				for k in [0, 1]:
					var pl: PackedVector3Array = cover.get_placements(k)
					var dmin := 99.0
					var dmax := -99.0
					for q in pl:
						var d := height(q.x, q.z) - (-0.6 + flood.x)
						dmin = minf(dmin, d)
						dmax = maxf(dmax, d)
					print("GRASS_WRACK %d placed, ground minus peak %.2f..%.2f m" % [pl.size(), dmin, dmax])
			if seed_down and season_map:
				_seed_down_view()
			if pollen_cloud and season_map:
				_pollen_cloud_view()
			if bamboo:
				# The bamboo culms near the view: where they stand, and where each lands in the frame.
				var bp: Array = cover.get_placements(0)
				var near := 0
				var nearest := 1e9
				for q in bp:
					var dq := Vector2(q.x - cam.global_position.x, q.z - cam.global_position.z).length()
					nearest = minf(nearest, dq)
					if dq < 30.0:
						near += 1
				print("GRASS_BAMBOO %d culms, %d within 30 m, nearest %.1f m" % [bp.size(), near, nearest])
				# GRASS_BAMBOO_LOOK=1: turn the view so the nearest grove frames its left side (the bamboo meadow shot).
				if bamboo_shot and bp.size() > 0:
					# The grove's downwind edge (the wind blows toward +x), looking out over the meadow downwind and a
					# little up, the culms overhead at the left, their torn leaves flying past against the sky.
					# An edge culm: none ahead of it toward +x within 25 m and 8 m to the side (open meadow beyond),
					# the nearest such to the default eye.
					# The eye a few metres inside a grove's edge, its edge culm 15 degrees left of the view (its crown
					# framing the left side), looking out over open meadow (no culm 6 to 22 m ahead in the frame's
					# middle) at another grove 25 to 70 m off across it (the clip's far tree mass), and downwind
					# (within 60 degrees of +x) so the torn leaves fly across the frame. The nearest such to the
					# default eye; the nearest open edge if none has a grove across.
					var bn: Array = [] # Culms within 110 m of the eye: the search is quadratic in them.
					for q in bp:
						if Vector2(q.x - cam.global_position.x, q.z - cam.global_position.z).length() < 110.0:
							bn.append(q)
					var eye0 := Vector2(cam.global_position.x, cam.global_position.z)
					bn.sort_custom(func(u, v): return Vector2(u.x, u.z).distance_squared_to(eye0) < Vector2(v.x, v.z).distance_squared_to(eye0))
					var edge: Vector3 = bp[0]
					var at2 := Vector2(edge.x - 3.5, edge.z + 2.2)
					var look2 := Vector2(1.0, -0.3).normalized()
					var best_far := -1
					var best_near := 0
					# The reference's framing, measured from its frames: a grove wall fills the left 40 percent of the
					# frame from the lens out, the meadow opens on the right 60 percent to trees 25 to 70 m off, and the
					# wind blows across the view out of the grove (torn leaves cross the sky left to right). So the eye
					# stands in the meadow 2.5 to 4 m right of a grove's edge culm (3.5 to 6.5 m, clear of its shrub mantle, when it has one; the shrubs close the left side too), looking within 25 degrees of square to
					# the wind (the wind, +x, is the view's right), and the candidate whose grove covers most of the left
					# 40 percent (2-degree bins of the frame's width, culms 2 to 15 m off, so their stems stand in the frame) with the right 60 percent clear
					# to 25 m wins; trees across the meadow break ties.
					var cells := {} # Culms by 2 m cell: the clearance test first, the scoring only where it passes.
					for r in bn:
						var ck := Vector2i(floori(r.x / 2.0), floori(r.z / 2.0))
						if not cells.has(ck):
							cells[ck] = []
						cells[ck].append(Vector2(r.x, r.z))
					var half_w := rad_to_deg(atan(tan(deg_to_rad(36.0)) * 324.0 / 576.0)) # The portrait frame's half width.
					var split := -half_w + 0.8 * half_w # The left 40 percent ends here.
					var best_score := -1e9
					var best_rise := 0.0
					# The groves' shrub mantle (make_bamboo_edge) is a band about 5 m either side of the edge: the eye
					# stands out of it in the meadow, so the shrubs and culms make the wall at the left.
					# Plants close by (Paulo, 2 Dec: "some closer vegetation"): the survey's upright plants (silver grass,
					# mugwort, paspalum, goldenrod) 1 to 6 m off in the open right side, a bonus of a point each up to 10.
					var upright_cells := {}
					for si in cover.biome.species.size():
						if (cover.biome.species[si] as PlantSpecies).has_meta("near_upright"):
							for r in cover.get_placements(si):
								if Vector2(r.x - cam.global_position.x, r.z - cam.global_position.z).length() < 110.0:
									var uk := Vector2i(floori(r.x / 4.0), floori(r.z / 4.0))
									if not upright_cells.has(uk):
										upright_cells[uk] = []
									upright_cells[uk].append(Vector2(r.x, r.z))
					var mantle := false
					var shrubs: Array = [] # The mantle's shrubs within 110 m of the eye.
					var shrub_cells := {}
					for si in cover.biome.species.size():
						if (cover.biome.species[si] as PlantSpecies).has_meta("grove_edge"):
							mantle = true
							for r in cover.get_placements(si):
								if Vector2(r.x - cam.global_position.x, r.z - cam.global_position.z).length() < 110.0:
									shrubs.append(r)
									var sk := Vector2i(floori(r.x / 2.0), floori(r.z / 2.0))
									if not shrub_cells.has(sk):
										shrub_cells[sk] = []
									shrub_cells[sk].append(Vector2(r.x, r.z))
					for qi in mini(bn.size(), 600):
						var q: Vector3 = bn[qi]
						for dist in ([3.5, 5.0, 6.5] if mantle else [2.5, 3.2, 4.0]):
							for yaw in [-90.0, -80.0, -100.0, -70.0, -110.0]:
								var lk: Vector2 = Vector2(1.0, 0.0).rotated(deg_to_rad(float(yaw)))
								var right: Vector2 = Vector2(-lk.y, lk.x)
								var cand: Vector2 = Vector2(q.x, q.z) + right * float(dist) - lk * 1.0
								var clear := true
								var cc := Vector2i(floori(cand.x / 2.0), floori(cand.y / 2.0))
								for gx in range(-1, 2):
									for gz in range(-1, 2):
										for r2 in cells.get(cc + Vector2i(gx, gz), []):
											if (r2 as Vector2).distance_to(cand) < 1.8:
												clear = false
								for gx in range(-1, 2):
									for gz in range(-1, 2):
										for r2 in shrub_cells.get(cc + Vector2i(gx, gz), []):
											if (r2 as Vector2).distance_to(cand) < 1.5:
												clear = false
								# No pond in the open right side within 40 m: the reference looks over meadow to the trees.
								for wa in [split + 2.0, (split + half_w) * 0.5, half_w - 2.0]:
									var wdir: Vector2 = lk.rotated(deg_to_rad(float(wa)))
									for wd in range(4, 44, 4):
										var wp: Vector2 = cand + wdir * float(wd)
										if not river and not farmland and height(wp.x, wp.y) < -0.5:
											clear = false
								if not clear:
									continue
								# The mantle's shrubs: they close the left side like the culms, and none may stand in
								# the open right side within 12 m.
								for r in shrubs:
									var srel: Vector2 = Vector2(r.x, r.z) - cand
									var sah: float = srel.dot(lk)
									if sah < 0.5 or sah > 40.0:
										continue
									var sang: float = rad_to_deg(atan2(srel.dot(right), sah))
									var sdd: float = srel.length()
									if sang > split and sang < half_w and sdd < 12.0:
										clear = false
										break
								if not clear:
									continue
								var bins := {}
								var blocked := false
								var far := 0
								for r in bn:
									var rel: Vector2 = Vector2(r.x, r.z) - cand
									var ahead: float = rel.dot(lk)
									if ahead < 0.5 or ahead > 70.0:
										continue
									var side: float = rel.dot(right)
									var ang: float = rad_to_deg(atan2(side, ahead))
									var dd: float = rel.length()
									if ang > split and ang < half_w and dd < 25.0:
										blocked = true
										break
									if ang >= -half_w and ang <= split and dd > 2.0 and dd < 15.0:
										# A crown about 1.5 m across covers this many 2-degree bins.
										var w: int = maxi(1, int(rad_to_deg(atan(0.75 / dd)) / 1.0))
										var b0: int = int((ang + half_w) / 2.0)
										for k in range(maxi(b0 - w, 0), mini(b0 + w + 1, int(ceil((split + half_w) / 2.0)))):
											bins[k] = true
									if ang > split and ang < half_w and dd > 25.0 and dd < 70.0:
										far += 1
								if blocked:
									continue
								for r in shrubs:
									var srel2: Vector2 = Vector2(r.x, r.z) - cand
									var sah2: float = srel2.dot(lk)
									if sah2 < 0.5 or sah2 > 40.0:
										continue
									var sang2: float = rad_to_deg(atan2(srel2.dot(right), sah2))
									var sdd2: float = srel2.length()
									if sang2 >= -half_w and sang2 <= split and sdd2 > 1.5:
										var sw: int = maxi(1, int(rad_to_deg(atan(1.0 / sdd2)) / 1.0))
										var sb0: int = int((sang2 + half_w) / 2.0)
										for k in range(maxi(sb0 - sw, 0), mini(sb0 + sw + 1, int(ceil((split + half_w) / 2.0)))):
											bins[k] = true
								var cover_left: float = float(bins.size()) / ceil((split + half_w) / 2.0)
								var near_up := 0
								var uc := Vector2i(floori(cand.x / 4.0), floori(cand.y / 4.0))
								for gx in range(-2, 3):
									for gz in range(-2, 3):
										for u in upright_cells.get(uc + Vector2i(gx, gz), []):
											var urel: Vector2 = (u as Vector2) - cand
											var uah: float = urel.dot(lk)
											var uang: float = rad_to_deg(atan2(urel.dot(right), uah))
											if uah > 0.5 and urel.length() > 1.0 and urel.length() < 6.0 and uang > split and uang < half_w:
												near_up += 1
								# The upright plants near the eye are counted, not scored: weighed in, they moved the eye off the
								# bamboo wall (round 18); _near_plants() sets them by the eye instead.
								var score: float = minf(cover_left, 1.0) * 100.0 + minf(far, 30)
								# The meadow rises to the right: in the clip (frame r0330) the sward's skyline climbs from
								# 318 px at the frame's centre to 290 px at its right edge, 3.5 degrees over the 22 degrees
								# out to it. The ground's own skyline here, 2 to 60 m out, against that rise.
								var eye_y: float = height(cand.x, cand.y) + 0.5
								var sky_at := func(deg: float) -> float:
									var dirv: Vector2 = lk.rotated(deg_to_rad(deg))
									var top := -90.0
									for sd2 in range(2, 61, 2):
										var sp: Vector2 = cand + dirv * float(sd2)
										top = maxf(top, rad_to_deg(atan2(height(sp.x, sp.y) - eye_y, float(sd2))))
									return top
								var rise: float = sky_at.call(22.0) - sky_at.call(0.0)
								# A tie-breaker only (at most a few points): weighed harder, it traded the left wall of culms
								# for a slope beside a lone shrub, the bench's ground having little relief by its groves.
								score -= 1.5 * minf(absf(rise - 3.5), 3.5)
								if score > best_score:
									best_score = score
									edge = q
									at2 = cand
									look2 = lk
									best_far = far
									best_near = near_up
									best_rise = rise
					print("GRASS_BAMBOO_FRAME left-wall cover score %.0f, skyline rise to the right %.1f deg (clip 3.5), %d upright plants 1-6 m off on the right" % [best_score, best_rise, best_near])
					print("GRASS_BAMBOO_EDGE %d culms of a grove across the meadow" % best_far)
					# The lens 0.42 m up, in the sward's top (its leaves arch over to 0.3 to 0.45 m): at 0.5 m it looked over
					# the leaf tips, and the ground falling away ahead of this spot hid the plants close by in the dark sward
					# (round 19, tried); the clip's near leaves stand over its skyline. The spot is still chosen at 0.5 m.
					var lens := float(OS.get_environment("GRASS_LENS")) if OS.get_environment("GRASS_LENS") != "" else 0.42 # Paulo's pick (2 Dec) between 0.35 and 0.5; GRASS_LENS=h tries another height.
					cam.global_position = Vector3(at2.x, height(at2.x, at2.y) + lens, at2.y)
					cam.look_at(cam.global_position + Vector3(look2.x, 0.22 * 1.044, look2.y))
					# The mist lies in the meadow round the eye (its height from the ground there, not the map's centre).
					var wenv := cam.get_world_3d().environment
					if wenv and wenv.fog_enabled:
						wenv.fog_height = height(at2.x, at2.y) - 0.2
					cam.fov = 72.0
					# The sun where the reference's glow is: its brightest sky (61 px mean, frame r0330) sits at the
					# frame's right edge, 4.8 degrees over the centre of a 72 degree frame pitched up 12.4, so about
					# 17 degrees up and 22 or more to the right of the view: a low sun ahead, the sward seen from its
					# shaded side. GRASS_SUN_FREE=1 keeps the fixed sun.
					if sun_node and OS.get_environment("GRASS_SUN_FREE") != "1":
						var fw := Vector2(look2.x, look2.y).normalized()
						var rt := Vector2(-fw.y, fw.x)
						# The glow is the sun behind the deck: among the headings the frame allows (its edge, 22 degrees,
						# out to 50) and 12 to 22 degrees up, the one whose ray meets the thickest cloud where it crosses
						# the deck's base (WeatherMap3D.find_sun_behind_cloud), so the eye stands in the deck's shadow as the
						# clip's does (unless --sun-right or --sun-elev was given).
						var wmap: WeatherMap3D = null
						for wn in get_children():
							if wn is WeatherMap3D:
								wmap = wn
						if wmap and not sun_elev_set and not sun_right_set:
							var hs := wmap.find_sun_behind_cloud(cam.global_position, Vector3(fw.x, 0.0, fw.y), Vector2(22, 50), Vector2(12, 22))
							sun_right = hs.x
							sun_elev = hs.y
							var sd0 := fw * cos(deg_to_rad(hs.x)) + rt * sin(deg_to_rad(hs.x))
							var run0 := maxf(wmap.get_cloud_base_now() - cam.global_position.y, 1.0) / tan(deg_to_rad(hs.y))
							print("GRASS_BAMBOO_SUN behind cover %.2f" % wmap.get_cloud_cover_at(cam.global_position + Vector3(sd0.x, 0.0, sd0.y) * run0))
						# The shower crossing the far meadow: one convective cell (WeatherMap3D.add_shower) of 500 m radius, its
						# centre 1.8 km out and a little right of the view, so its curtain hangs over the far trees' feet
						# and the eye stays dry; aged 600 s, past its ramp, so it is raining already.
						if wmap and wmap.rain_curtains:
							var ctr := Vector2(cam.global_position.x, cam.global_position.z) + fw * 1800.0 + rt * 250.0
							var sid := wmap.add_shower(ctr, 500.0)
							wmap.snap_to_settings()
							wmap.set_storm_age(sid, 600.0)
						# The clip's far trees: small broadleaf trees across the meadow, centre to right of the frame, about
						# 5 to 8 m. Here the satoyama coppice that borders such meadows: konara oak with some sawtooth oak,
						# coupes 8 and 10 years after the cut (6.4 to 8.6 m; trees.md 5bp), in discs 30 to 40 m out.
						# Off by default: Paulo prefers the open horizon (2 Dec); GRASS_DIAG=oaks puts the coppice in.
						if OS.get_environment("GRASS_DIAG").contains("oaks"):
							_far_oaks(Vector2(cam.global_position.x, cam.global_position.z), fw, rt)
						if not OS.get_environment("GRASS_DIAG").contains("nonear") and not docs_view:
							_near_plants()
						var sd := fw * cos(deg_to_rad(sun_right)) + rt * sin(deg_to_rad(sun_right))
						sun_node.rotation_degrees = Vector3(-sun_elev, rad_to_deg(atan2(sd.x, sd.y)), 0)
						print("GRASS_BAMBOO_SUN %.0f deg up, %.0f deg right of the view" % [sun_elev, sun_right])
					# What the view holds of the groves: culm tops (5 m up) in the frame, by distance.
					var seen := [0, 0, 0]
					for q in bn:
						var top := Vector3(q.x, q.y + 5.0, q.z)
						if cam.is_position_in_frustum(top):
							var dd := top.distance_to(cam.global_position)
							seen[0 if dd < 10.0 else (1 if dd < 30.0 else 2)] += 1
							if dd > 30.0 and OS.get_environment("GRASS_DIAG").contains("bamboo"):
								print("GRASS_BAMBOO_FAR %.0f m at %s" % [dd, cam.unproject_position(top)])
					print("GRASS_BAMBOO_VIEW eye %s edge %s culm tops in frame: %d under 10 m, %d 10-30 m, %d past 30 m" % [cam.global_position, edge, seen[0], seen[1], seen[2]])
					# Depth of field: the near grass and the far meadow soft. The clip's clouds keep finer detail (band-pass
					# 1-2 px energy 0.0123 in r0330's sky; ours 0.0030 with the far blur, 0.0079 without), but without it
					# the cloud march's stair steps show along the deck's lower edge, so the blur stays until the clouds
					# thread removes them. GRASS_DIAG=nofardof renders without it.
					var ca := CameraAttributesPractical.new()
					ca.dof_blur_near_enabled = true
					ca.dof_blur_near_distance = 0.6
					ca.dof_blur_near_transition = 0.5
					ca.dof_blur_far_enabled = not OS.get_environment("GRASS_DIAG").contains("nofardof")
					ca.dof_blur_far_distance = 40.0 # The grove across the meadow soft but legible, as the clip's tree mass.
					ca.dof_blur_far_transition = 40.0
					ca.dof_blur_amount = 0.08
					# The lens's own falloff to the corners (CameraAttributes.natural_vignetting, cos^4 of the field angle):
					# the clip's corners are 0.4 of its centre, a real lens's natural falloff and its sensor's.
					ca.natural_vignetting = true
					cam.attributes = ca
					if docs_view:
						# The site's species-mix frame (GRASS_DOCS=1, 1920 x 1080): from 1.5 m, looking across open meadow
						# 8 degrees down at a grove, a 40 degree frame (nothing nearer than about 3 m); no lens blur.
						# The spot: on the plants' map, open meadow (no grove) 3 to 22 m ahead across the frame, a grove
						# 24 to 36 m ahead; the nearest such to the map's middle.
						var gsp: PlantSpecies = cover.biome.species[0]
						var dat := Vector2.ZERO
						var dlk := Vector2(0, -1)
						var dbest := INF
						for gx in range(-36, 37, 3):
							for gz in range(-36, 37, 3):
								for yaw in range(0, 360, 30):
									var lk := Vector2(1, 0).rotated(deg_to_rad(float(yaw)))
									var c := Vector2(gx, gz)
									var ok := true
									for side in [-0.5, 0.0, 0.5]:
										for d in range(3, 23, 2):
											var q: Vector2 = c + lk.rotated(side) * float(d)
											if gsp.get_patch_weight(Vector3(q.x, 0, q.y)) > 0.05 or height(q.x, q.y) < -0.4:
												ok = false
									var far := 0
									for d in range(24, 37, 3):
										var q2: Vector2 = c + lk * float(d)
										if absf(q2.x) < 46.0 and absf(q2.y) < 46.0 and gsp.get_patch_weight(Vector3(q2.x, 0, q2.y)) > 0.5:
											far += 1
									# The grove across the whole back of the frame (its edges 33 degrees off axis at 40 vertical, 16:9): past the
									# plants' map the ground is bare, so no ray may reach it over open meadow.
									var walled := true
									for side in [-0.57, -0.38, -0.19, 0.19, 0.38, 0.57]:
										var hit := false
										for d in range(20, 41, 2):
											var q3: Vector2 = c + lk.rotated(side) * float(d)
											if absf(q3.x) > 46.0 or absf(q3.y) > 46.0:
												break
											if gsp.get_patch_weight(Vector3(q3.x, 0, q3.y)) > 0.5:
												hit = true
												break
										walled = walled and hit
									if ok and walled and far >= 2 and c.length() < dbest:
										dbest = c.length()
										dat = c
										dlk = lk
						cam.global_position = Vector3(dat.x, height(dat.x, dat.y) + 1.5, dat.y)
						cam.look_at(cam.global_position + Vector3(dlk.x, -tan(deg_to_rad(8.0)), dlk.y))
						cam.fov = 40.0
						# No height fog: the shot's low mist sits by the lens's spot's ground and drowned this lower
						# meadow under a grey sheet.
						if wenv:
							wenv.fog_enabled = false
						ca.dof_blur_near_enabled = false
						ca.dof_blur_far_enabled = false
						# Exposed as a camera meters a scene: its mean luminance at 12.7% (a reflected-light meter's
						# calibration, ISO 2720, K = 12.5). The first daylight frame metered 2.4%: x5.3 (GRASS_DOCS_EV
						# overrides).
						ca.exposure_multiplier = float(OS.get_environment("GRASS_DOCS_EV")) if OS.get_environment("GRASS_DOCS_EV") != "" else 5.3
						print("GRASS_BAMBOO_DOCS view from %s along %s (%s)" % [cam.global_position, dlk, "found" if dbest < INF else "none found"])
						if OS.get_environment("GRASS_DIAG").contains("topdown"):
							# Diagnostic: straight down from 9 m over the meadow 6 m ahead (+x right of frame = world +x).
							var tgt := cam.global_position + Vector3(dlk.x, 0, dlk.y) * 6.0
							cam.global_position = Vector3(tgt.x, height(tgt.x, tgt.z) + float(OS.get_environment("GRASS_TOP_H") if OS.get_environment("GRASS_TOP_H") != "" else "9"), tgt.z)
							cam.look_at(cam.global_position + Vector3(0, -1, 0), Vector3(0, 0, -1))
						if OS.get_environment("GRASS_DIAG").contains("dumpplace"):
							# Diagnostic: every species' placements within 20 m of the eye, for a pattern check.
							var dump := {}
							for si in cover.biome.species.size():
								var pts: PackedVector3Array = cover.get_placements(si)
								var near_pts := []
								for q in pts:
									if Vector2(q.x - cam.global_position.x, q.z - cam.global_position.z).length() < 20.0:
										near_pts.append([q.x, q.z])
								var spn: PlantSpecies = cover.biome.species[si]
								dump["%d %s" % [si, spn.meshes[0].resource_name if spn.meshes.size() > 0 and spn.meshes[0] else ""]] = near_pts
							var fdump := FileAccess.open(OS.get_environment("GRASS_DUMP"), FileAccess.WRITE)
							fdump.store_string(JSON.stringify(dump))
							fdump.close()
							print("GRASS_DUMPED")
							get_tree().quit()
				elif OS.get_environment("GRASS_BAMBOO_LOOK") != "" and bp.size() > 0:
					var best: Vector3 = bp[0]
					for q in bp:
						if Vector2(q.x - cam.global_position.x, q.z - cam.global_position.z).length() < Vector2(best.x - cam.global_position.x, best.z - cam.global_position.z).length():
							best = q
					# Downwind of the grove (the bench wind blows toward +x): the grove at the left, its torn leaves
					# crossing the frame a few metres off.
					var eye := cam.global_position.y - height(cam.global_position.x, cam.global_position.z)
					# The middle of the grove round that culm, which stands to the left of the frame, 8 m ahead.
					var g := Vector2()
					var gn := 0
					for q in bp:
						if Vector2(q.x - best.x, q.z - best.z).length() < 10.0:
							g += Vector2(q.x, q.z)
							gn += 1
					g /= maxf(gn, 1)
					var at := g + Vector2(4.0, 8.0)
					cam.global_position = Vector3(at.x, height(at.x, at.y) + eye, at.y)
					cam.look_at(cam.global_position + Vector3(-0.2, 0.15, -1.0))
			if OS.get_environment("GRASS_STOCK") != "":
				for k in 4:
					var sc: Array = []
					for q in cover.get_placements(k):
						var sp2 := cam.unproject_position(q) if cam and not cam.is_position_behind(q) else Vector2(-1, -1)
						sc.append("%s->%s" % [str(Vector3(q).snapped(Vector3.ONE * 0.1)), str(sp2.round())])
					print("GRASS_STOCK %d (%d): %s" % [k, int((cover.biome.species[k] as PlantSpecies).get_meta("plant_preset", -1)), ", ".join(sc)])
			print("GRASS_COVER %s = %s ms=%.1f" % ["(tree, bramble, bracken, foxglove) flowers, sedge, plantain, clover, nettle, dock, thistle, tussock, yarrow, dry grass, tall flowers, tall dry flowers (fern, bilberry, moss, litter)", str(counts), cover.get_populate_time_msec()])
			if ug_field:
				ug_field.populate()
				print("GRASS_UNDERGROWTH placements=%d" % ug_field.get_placements(0).size())
				for g in [grass, under, turf]:
					if g:
						g.rebuild()
				_frame_undergrowth()
			if mounds_view != "":
				for g in [grass, under, turf]:
					if g:
						g.undergrowth_field = g.get_path_to(cover) # Its mounds keep the blades out.
				_frame_mounds()
			if forest:
				grass.rebuild()
				under.rebuild()
				turf.rebuild()
				if clearing >= 0:
					_frame_clearing()
				else:
					_frame_forest()
					if mushroom_view != "":
						_frame_mushrooms()
					if rocks > 0:
						# --forest --rocks: deep in the wood (the point within 40 m with the most
						# trunks within 12 m), looking where the wood runs on longest, down at the
						# floor 2.2 m ahead; rocks there (one big one in the middle), the floor placed
						# again around them. The stand-in trunks only cast their shadows.
						var tl := cover.get_placements(0)
						var c0 := cam.global_position
						var in_eye := c0
						var most := -1
						for gx in range(-10, 11):
							for gz in range(-10, 11):
								var cand := c0 + Vector3(gx * 4.0, 0, gz * 4.0)
								var cnt := 0
								for t in tl:
									if Vector2(t.x - cand.x, t.z - cand.z).length() < 12.0:
										cnt += 1
								if cnt > most:
									most = cnt
									in_eye = cand
						# Down-sun, so the rock's foot is lit from behind the camera.
						var f := -sun_node.global_transform.basis.z
						f.y = 0.0
						f = f.normalized()
						in_eye -= f * 4.0
						print("GRASS_ROCK_FRAME eye=%s dir=%s" % [str(in_eye), str(f)])
						cam.position = Vector3(in_eye.x, height(in_eye.x, in_eye.z) + 1.5, in_eye.z)
						var at := in_eye + f * 2.6
						cam.look_at(Vector3(at.x, height(at.x, at.z), at.z))
						_place_rocks()
						cover.populate()
						for ch in cover.get_children(true):
							if ch is MultiMeshInstance3D and ch.multimesh and ch.multimesh.mesh and ch.multimesh.mesh.get_aabb().size.y > 4.0:
								ch.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_SHADOWS_ONLY
						grass.rebuild()
						under.rebuild()
						turf.rebuild()
			if swamp:
				var lilies := cover.get_placements(0)
				var floating := 0
				for q in lilies:
					if absf(q.y + 0.6) < 0.02: floating += 1
				print("GRASS_SWAMP lilies=%d on_the_surface=%d" % [lilies.size(), floating])
				if lilies.size() > 0 and swamp_close:
					var l: Vector3 = lilies[0]
					cam.position = l + Vector3(2.5, 1.6, 2.5)
					cam.look_at(l)
	if trample and n > 2:
		_move(dt)
	# GRASS_DIAG=viewtime: each frame's time and the live-view match's state, to see the readback
	# land without a hitch.
	if OS.get_environment("GRASS_DIAG").contains("viewtime") and n > 5:
		var pv: Dictionary = grass.get_far_published()
		print("GRASS_VIEWTIME n=%d dt_ms=%.1f state=%d round=%d scale=%s" % [n, dt * 1000.0, pv["view_state"], pv["view_round"], str(pv["view_scale"])])
	# The hedges (hundreds of dense segments) only for the last 40 frames: the software rasteriser
	# takes tens of seconds a frame with them, and the far bake and live match do not need them.
	if crop_fields and not test and n > 2:
		for h in grass.get_children(true):
			if h.name == "Hedges":
				h.visible = n >= frames - 40 # Long enough for the temporal AA to settle on them.
	if n == frames - 30 and not test:
		t_frames = Time.get_ticks_usec()
	if test and crop_name != "":
		if n == frames:
			_crop_checks()
		return
	if test and n == frames:
		_run_checks()
	if test and n > frames:
		if not checks_done: # The checks wait a few frames (mounds are followed twice a second).
			return
		if _trample_checks(dt):
			print("GRASS_RESULT ", "PASS" if fails == 0 else "FAIL (%d)" % fails)
			get_tree().quit(1 if fails > 0 else 0)
		return
	if test:
		return
	if dolly and n >= 20:
		# Every walking frame's wall time and the tiles it built: what crossing a tile row costs.
		var now_us := Time.get_ticks_usec()
		var tb: Vector3i = grass.get_tile_builds()
		if dolly_last_us > 0:
			print("GRASS_DOLLY n=%d ms=%.1f built=%s grass_build_ms=%.1f ring_ms=%.1f" % [n, (now_us - dolly_last_us) / 1000.0, str(tb - dolly_builds), grass.get_build_time_msec(), grass.get_ring_build_msec()])
			if cover and cover.streaming:
				# VegetationField3D's own main-thread share (tile commits, then draw blocks rebuilt; --no-draw-blocks A/B).
				var vs: Dictionary = cover.get_stream_frame_stats()
				print("VEG_DOLLY n=%d stream_ms=%.2f blocks_ms=%.2f block_nodes=%d patches=%d overflow=%d rebuilds=%d waiting=%d" % [n, vs["stream_ms"], vs["blocks_ms"], vs["block_nodes"], vs.get("block_patches", 0), vs.get("block_overflow", 0), vs.get("block_rebuilds", 0), vs.get("block_waiting", 0)])
		dolly_last_us = now_us
		dolly_builds = tb
		# Walk into the land: plants grow in one by one as they come into range.
		var fwd := -cam.global_transform.basis.z
		fwd.y = 0.0
		var p := cam.position + fwd.normalized() * dolly_step
		cam.position = Vector3(p.x, height(p.x, p.z) + 2.0, p.z)
	# Before/after of the far colour bake: the earlier hand-matched far colour, set over the baked one.
	if OS.get_environment("GRASS_DIAG").contains("handfar") and n == frames - 5:
		var bl := grass.base_color.srgb_to_linear()
		var tl := grass.tip_color.srgb_to_linear()
		var dl := grass.dry_color.srgb_to_linear()
		var hand := bl.lerp(tl, 0.65).lerp(dl, grass.dryness * 0.35) * 0.355
		RenderingServer.global_shader_parameter_set("grass_ground_far", Vector4(hand.r, hand.g, hand.b, 1.0))
	if bamboo_shot and n == 20 and bamboo_mix and has_node("Cover"):
		var want := []
		for k in bamboo_mix.get_species_count():
			want.append(bamboo_mix.get_frequency(k))
		print("GRASS_BAMBOO_MIX placed %s against measured %s" % [bamboo_mix.get_placed_frequencies(get_node("Cover")), want])
	if bamboo_shot and n == 20:
		var fe := get_viewport().get_camera_3d().get_world_3d().environment
		for wn in get_children():
			if wn is WeatherMap3D:
				print("GRASS_BAMBOO_RAIN %.2f mm/h, extinction %.4f /m" % [wn.get_rain_at(cam.global_position), wn.get_precipitation_extinction_at(cam.global_position)])
				var ahead := []
				var fwd3 := -cam.global_transform.basis.z
				fwd3 = Vector3(fwd3.x, 0.0, fwd3.z).normalized()
				for dd in [20.0, 50.0, 100.0, 300.0]:
					ahead.append(snappedf(wn.get_rain_at(cam.global_position + fwd3 * dd), 0.01))
				print("GRASS_BAMBOO_RAIN_AHEAD mm/h at 20, 50, 100, 300 m: %s, storms %d" % [ahead, wn.get_storm_count() if wn.has_method("get_storm_count") else -1])
				# The sun through the deck at the eye, and the share of the land round it (500 m) in the deck's shadow.
				var lit := 0.0
				for k in 64:
					var ang := k * 2.399963
					var rr := 500.0 * sqrt((k + 0.5) / 64.0)
					lit += wn.get_sun_visibility_at(cam.global_position + Vector3(cos(ang) * rr, 0.0, sin(ang) * rr)) / 64.0
				print("GRASS_BAMBOO_SUNLIT eye %.2f, land round it %.2f, cover %.2f" % [wn.get_sun_visibility_at(cam.global_position), lit, wn.get_cloud_cover_at(cam.global_position)])
		print("GRASS_BAMBOO_AIR fog %s %.4f /m aerial %.2f height %.2f, volumetric %s %.4f /m" % [fe.fog_enabled, fe.fog_density, fe.fog_aerial_perspective, fe.fog_height, fe.volumetric_fog_enabled, fe.volumetric_fog_density])
	if bamboo and n % 10 == 0 and has_node("LeafFall"):
		var lfn: LeafFall3D = get_node("LeafFall")
		# Leaves in the air in the frame, and those within 15 m of the eye.
		var in_air := 0
		var in_frame := 0
		var near_frame := 0
		var air_h := 0.0
		for st in lfn.get_leaf_states():
			if st.w > 0.5:
				continue
			in_air += 1
			var lp := Vector3(st.x, st.y, st.z)
			air_h += lp.y - height(lp.x, lp.z)
			if cam.is_position_in_frustum(lp):
				in_frame += 1
				if lp.distance_to(cam.global_position) < 15.0:
					near_frame += 1
		print("GRASS_BAMBOO_LEAVES frame %d: crowns %d kinds %d leaves %d lifted %d, in the air %d (mean %.1f m up), in frame %d, within 15 m %d" % [n, lfn.get_crown_count(), lfn.get_kind_count(), lfn.get_leaf_count(), lfn.get_lifted_count(), in_air, air_h / maxf(in_air, 1), in_frame, near_frame])
	if not clip.is_empty() and n == clip_from and get_process_delta_time() > 0.25:
		push_warning("--clip on the real-time clock (%.1f s a frame): the clip will jitter; pass --fixed-fps 30" % get_process_delta_time())
	if not clip.is_empty() and n >= clip_from:
		await RenderingServer.frame_post_draw
		get_viewport().get_texture().get_image().save_png(clip.path_join("f%03d.png" % (n - clip_from)))
		if n >= frames:
			get_tree().quit()
		return
	if far_match and n == 3:
		# Variants of the tall grass, to see whether the far colour follows the blades.
		match OS.get_environment("GRASS_VARIANT"):
			"dry":
				grass.dryness = 0.8
				grass.tip_color = Color(0.62, 0.55, 0.25)
			"lawn":
				grass.blade_height = Vector2(0.08, 0.18)
				grass.density = 900.0
			"lean":
				grass.lean = 1.0
			"dark":
				grass.base_color = Color(0.03, 0.08, 0.02)
				grass.tip_color = Color(0.15, 0.3, 0.06)
	if far_match and n == frames:
		await RenderingServer.frame_post_draw
		far_a = _region_mean()
		get_viewport().get_texture().get_image().save_png("user://far_match_a.png")
		grass.radius = 10.0
		if far_cover:
			ground_mat.set_shader_parameter("far_from", 10.0)
		return
	if far_match and n == frames + 12:
		await RenderingServer.frame_post_draw
		var b := _region_mean()
		get_viewport().get_texture().get_image().save_png("user://far_match_b.png")
		print("GRASS_FAR_MATCH blades=%s far_ground=%s ratio=%s" % [str(far_a), str(b), str(Color(far_a.r / b.r, far_a.g / b.g, far_a.b / b.b))])
		var pub: Dictionary = grass.get_far_published()
		print("GRASS_FAR_VIEW scale=%s ratio=%s pairs=%d state=%d msec=%.2f" % [str(pub["view_scale"]), str(pub["view_ratio"]), pub["view_pairs"], pub["view_state"], pub["view_msec"]])
		# The earlier hand-matched colour, for comparison.
		var bl := grass.base_color.srgb_to_linear()
		var tl := grass.tip_color.srgb_to_linear()
		var dl := grass.dry_color.srgb_to_linear()
		var old := bl.lerp(tl, 0.6).lerp(dl, grass.dryness * 0.35) * 0.32
		print("GRASS_FAR_COLOURS published=%s old=%s" % [str(grass.get_far_color()), str(old)])
		RenderingServer.global_shader_parameter_set("grass_ground_far", Vector4(old.r, old.g, old.b, 1.0))
		return
	if far_match and n == frames + 24:
		await RenderingServer.frame_post_draw
		var c := _region_mean()
		print("GRASS_FAR_MATCH old far_ground=%s ratio=%s" % [str(c), str(Color(far_a.r / c.r, far_a.g / c.g, far_a.b / c.b))])
		# A white far colour: the light on the far ground, so blades over it is the albedo it needs.
		RenderingServer.global_shader_parameter_set("grass_ground_far", Vector4(1, 1, 1, 1))
		return
	if far_match and n == frames + 36:
		await RenderingServer.frame_post_draw
		far_w = _region_mean()
		RenderingServer.global_shader_parameter_set("grass_ground_far", Vector4(0, 0, 0, 1))
		return
	if far_match and n == frames + 48:
		# Black: what the far ground shows besides its albedo (bare ground, sheen), so the albedo
		# that matches the blades is (blades - black) / (white - black).
		await RenderingServer.frame_post_draw
		var k := _region_mean()
		var w := far_w
		var need := Color((far_a.r - k.r) / (w.r - k.r), (far_a.g - k.g) / (w.g - k.g), (far_a.b - k.b) / (w.b - k.b))
		var got := grass.get_far_color()
		print("GRASS_FAR_NEED white=%s black=%s needed=%s published=%s baked=%s published/needed=%s" % [str(w), str(k), str(need), str(got), str(grass.is_far_color_baked()), str(Color(got.r / need.r, got.g / need.g, got.b / need.b))])
		# The white and black above went through the sun-azimuth factor too, so published/needed is
		# the match with it; without it the far ground would show the plain mean.
		# The sun term GrassField3D publishes (grass_ground_sun), from the bench's sun.
		var ld := -sun_node.global_transform.basis.z
		var lh := Vector2(ld.x, ld.z).length()
		var sun_v := Vector4(ld.x / lh, ld.z / lh, minf(lh / cos(deg_to_rad(30.0)), 1.15) * clampf((-ld.y + 0.05) / 0.1, 0.0, 1.0), 0.0)
		var lobes := grass.get_far_color_lobes()
		var fwd := -cam.global_transform.basis.z
		var c1 := Vector2(fwd.x, fwd.z).normalized().dot(Vector2(sun_v.x, sun_v.y))
		var f := Color(1, 1, 1)
		for i in 3:
			f[i] = maxf(1.0 + sun_v.z * (lobes[0][i] * c1 + lobes[1][i] * (2.0 * c1 * c1 - 1.0)), 0.1)
		print("GRASS_FAR_AZIMUTH cos=%.2f strength=%.2f factor=%s lobes=%s ratio_with=%s ratio_without=%s" % [c1, sun_v.z, str(f), str(lobes), str(Color(got.r / need.r, got.g / need.g, got.b / need.b)), str(Color(got.r / (need.r * f.r), got.g / (need.g * f.g), got.b / (need.b * f.b)))])
		get_tree().quit()
		return
	if n == maxi(frames - 4, 1) and t_frames == 0:
		RenderingServer.get_perf_feature_counters() # asks for the GPU's own counts, printed at the shot
	if far_match or n < frames:
		return
	# The scene's clock stops at the shot's frame (wind, clouds, falling leaves), so a path traced frame, which waits
	# below, shows the same moment as the raster one: a raster/PT pair is then a true A/B (3 Dec: an r24 pair taken
	# at different cloud times showed shafts and backlit grass in one mode only).
	# A --go shot's runs on until the frame it saves, or the upscaler would gather a scene that stands still.
	if not _go:
		Engine.time_scale = 0.0
	# Path traced: wait for every surface's first vertex capture and BLAS (built under a per-frame
	# budget, so a dense meadow takes more than the default frames; captured too early the grass
	# blades were missing from the frame).
	if not raster and n < frames + 600 and get_viewport().get_render_info(Viewport.RENDER_INFO_TYPE_VISIBLE, Viewport.RENDER_INFO_RT_PENDING_SURFACES) > 0:
		return
	Engine.time_scale = 0.0
	if not raster and n > frames:
		print("GRASS_PT_READY after %d frames" % n)
	if _t_phase == 0:
		_t("shot_ready")
		_t_cache("at the shot")
		_t_phase = 1
	if not raster:
		# The path tracer's upkeep in the last frame (issue 430): acceleration structures built and refit, vertices
		# captured, dynamic surfaces updated or held by the budget.
		var vp := get_viewport()
		var rti := PackedStringArray()
		for kv in [["tlas_instances", Viewport.RENDER_INFO_RT_TLAS_INSTANCES], ["blas_builds", Viewport.RENDER_INFO_RT_BLAS_BUILDS], ["blas_refits", Viewport.RENDER_INFO_RT_BLAS_REFITS], ["tris_built", Viewport.RENDER_INFO_RT_TRIANGLES_BUILT], ["tris_refit", Viewport.RENDER_INFO_RT_TRIANGLES_REFIT], ["captured_meshes", Viewport.RENDER_INFO_RT_CAPTURED_MESHES], ["captured_vertices", Viewport.RENDER_INFO_RT_CAPTURED_VERTICES], ["dynamic_updated", Viewport.RENDER_INFO_RT_DYNAMIC_UPDATED], ["dynamic_held", Viewport.RENDER_INFO_RT_DYNAMIC_HELD], ["budget_limited", Viewport.RENDER_INFO_RT_DYNAMIC_BUDGET_LIMITED]]:
			rti.append("%s=%d" % [kv[0], vp.get_render_info(Viewport.RENDER_INFO_TYPE_VISIBLE, kv[1])])
		print("GRASS_RT ", " ".join(rti))
	if t_frames == 0: # The timed frames print their own.
		print(_perf_features_report(RenderingServer.get_perf_feature_counters(), 1))
	# Shadow pass primitives and draws (all cascades), beside the camera's: the fullest of the last four frames, since the
	# far cascades are drawn every other frame and one frame alone reads high or low by chance.
	var shadow_prims := Vector3i()
	for counted in _prims_last:
		shadow_prims = shadow_prims.max(counted)
	print("GRASS_SHADOW_PRIMS shadow=%d draws=%d visible=%d" % [shadow_prims.x, shadow_prims.y, shadow_prims.z])
	set_process(false)
	if t_frames > 0:
		var blades := grass.get_blade_count() + (under.get_blade_count() if under else 0)
		# Over the frames since the clock started: path traced, that runs on past --frames until every surface is ready.
		var timed := maxi(n - (frames - 30), 1)
		print("GRASS_FRAME_MS %.1f blades=%d (over %d frames)" % [(Time.get_ticks_usec() - t_frames) / (1000.0 * timed), blades, timed])
	if far_grass > 0:
		print("GRASS_FAR_RINGS %s: ring blades %d in %d tiles, last build %.1f ms, shell columns %d in %d tiles, near blades %d, memory +%.1f MB, primitives %d, draw calls %d" % [
			["", "on", "off", "rings"][far_grass], grass.get_ring_blade_count(), grass.get_ring_tile_count(), grass.get_ring_build_msec(), grass.get_shell_column_count(), grass.get_shell_tile_count(), grass.get_blade_count(),
			(OS.get_static_memory_usage() - far_mem0) / 1048576.0, Performance.get_monitor(Performance.RENDER_TOTAL_PRIMITIVES_IN_FRAME), Performance.get_monitor(Performance.RENDER_TOTAL_DRAW_CALLS_IN_FRAME)])
		if cover:
			# The plants drawn (the far tail's share: VegetationField3D.far_reach).
			var inst := 0
			var shells := 0
			for c in cover.get_children(true):
				if c.name.begins_with("FarShell"):
					shells += 1
				if c is MultiMeshInstance3D and c.multimesh and not c.name.begins_with("FarVolume"):
					inst += c.multimesh.instance_count
			print("GRASS_FAR_COVER far_reach %.1f: plant instances %d, far shell columns %d in %d tiles" % [cover.far_reach, inst, cover.get_far_shell_column_count(), shells])
	await RenderingServer.frame_post_draw
	if OS.get_environment("GRASS_STILL") == "1":
		# GrassField3D/VegetationField3D.still_shot: settled and frozen by now; memory against the run's start.
		print("GRASS_STILL frozen grass=%s cover=%s memory %.0f MB" % [grass.is_still_frozen(), cover.is_still_frozen() if cover else "-", OS.get_static_memory_usage() / 1048576.0])
	if realtime > 0.0:
		await _time_realtime()
	if raster_time > 0:
		await _time_raster()
	if prims:
		await _print_prims()
	# CPU and GPU memory at the capture (the path tracer's CPU copies of MultiMesh records count in static memory).
	if deer_wood >= 0.0:
		# The crowns' shade along the view (0 open sky): the sward rule wants it under 0.3.
		var sh := PackedStringArray()
		var fwd := -cam.global_transform.basis.z
		fwd = Vector3(fwd.x, 0.0, fwd.z).normalized()
		for d in [1.0, 3.0, 6.0, 10.0, 15.0, 20.0, 25.0]:
			sh.append("%d m %.2f" % [d, cover.get_shade_at(cam.global_position + fwd * d)])
		print("GRASS_DEER_SHADE ", ", ".join(sh))
	print("GRASS_MEM static_mb=%.1f video_mb=%.1f" % [Performance.get_monitor(Performance.MEMORY_STATIC) / 1048576.0, Performance.get_monitor(Performance.RENDER_VIDEO_MEM_USED) / 1048576.0])
	if not raster:
		# The board's own memory readout as the path tracer holds it (issue 430: is video memory overflowing into
		# system memory?). nvidia-smi only where there is one.
		var smi := []
		if OS.execute("nvidia-smi", ["--query-gpu=name,memory.used,memory.total,utilization.gpu", "--format=csv,noheader"], smi) == 0 and not smi.is_empty():
			print("GRASS_GPU_SMI ", String(smi[0]).strip_edges())
	if not out.is_empty():
		if burn_age >= 0.0 and OS.get_environment("GRASS_NO_FLUSH") != "":
			# The before frame: the regrowth flush off (its colour alone).
			if OS.get_environment("GRASS_NO_FLUSH") == "1":
				(grass.get_material() as ShaderMaterial).set_shader_parameter("burn_flush_rect", Vector4())
			for i in 3:
				await RenderingServer.frame_post_draw
		if OS.get_environment("GRASS_FIBRE") == "ab":
			for i in 30: # Everything streamed in before the pair is taken.
				await RenderingServer.frame_post_draw
		get_viewport().get_texture().get_image().save_png(out)
		print("saved ", out)
		if _t_phase == 1:
			_t("saved")
			_t_phase = 2
		if burn_age >= 0.0 and OS.get_environment("GRASS_NO_FLUSH") == "ab":
			# The same frame again with the regrowth flush off: out_noflush.png.
			(grass.get_material() as ShaderMaterial).set_shader_parameter("burn_flush_rect", Vector4())
			for i in 3:
				await RenderingServer.frame_post_draw
			get_viewport().get_texture().get_image().save_png(out.get_basename() + "_noflush.png")
		if OS.get_environment("GRASS_FIBRE") == "ab":
			# The same frame again without the fibre shading (GrassField3D.fibre_shading 0): out_nofibre.png.
			grass.fibre_shading = 0.0
			for i in 30:
				await RenderingServer.frame_post_draw
			get_viewport().get_texture().get_image().save_png(out.get_basename() + "_nofibre.png")
		if OS.get_environment("GRASS_REST") == "ab":
			# The rest pose, then the rest variants through their transforms, in place of the raster blades.
			var rest_mat := grass.get_material() as ShaderMaterial
			var rest_code: String = rest_mat.shader.code.replace("IN_RT_REST", "true")
			for k in 3:
				var rest_sh := Shader.new()
				rest_sh.code = rest_code if k == 0 else rest_code.replace("shader_type spatial;", "shader_type spatial;\n#define GRASS_REST_SELF_TEST")
				if k == 2:
					# Bins a thousand times finer: the transform alone, which should match the rest pose to rounding.
					rest_sh.code = rest_sh.code.replace("#define GRASS_REST_LEAN_BINS 16", "#define GRASS_REST_LEAN_BINS 1024").replace("#define GRASS_REST_ARC_BINS 9", "#define GRASS_REST_ARC_BINS 1023").replace("#define GRASS_REST_BITE_BINS 4", "#define GRASS_REST_BITE_BINS 1024")
				rest_mat.shader = rest_sh
				for i in 30:
					await RenderingServer.frame_post_draw
				get_viewport().get_texture().get_image().save_png(out.get_basename() + ["_rest.png", "_restvar.png", "_restfine.png"][k])
	if _shot_i + 1 < _shots.size():
		_next_shot()
		return
	get_tree().quit()


# Far rings (GrassField3D.far_rings, docs/ideas/grass.md "Far grass"): one set of blades past the near tiles, each
# with its rank, kept by the shader while rank < (start / distance)^2: the kept blades thin with the square of the
# distance, so many per square metre at the start and a quarter of that at twice it.
func _far_ring_checks() -> void:
	var c := Vector2(cam.global_position.x, cam.global_position.z)
	var start := grass.radius * 0.97 - grass.radius * 0.37
	var near := 0
	var far := 0
	var bad := 0
	for ch in grass.get_children(true):
		if ch is MultiMeshInstance3D and str(ch.name).begins_with("GrassRing"):
			var mm: MultiMesh = ch.multimesh
			for i in mm.instance_count:
				var cd := mm.get_instance_custom_data(i)
				if cd.r <= 0.0:
					continue # Dropped by the rules in the GPU fill (a zero record).
				var p: Vector3 = ch.global_transform * mm.get_instance_transform(i).origin
				var d := Vector2(p.x, p.z).distance_to(c)
				var rank := pow(2.0, -floorf(cd.a) / 1024.0)
				if cd.g >= 0.0:
					bad += 1
				# A sector across the map (-x), clear of its edge and the pond.
				var dir := (Vector2(p.x, p.z) - c).normalized()
				if dir.dot(Vector2(-1, 0)) < cos(deg_to_rad(25.0)):
					continue
				if rank < minf(1.0, (start / d) * (start / d)):
					if d > start and d < start + 2.0:
						near += 1
					elif d > 1.4 * start and d < 1.4 * start + 2.8:
						far += 1
	# Bands at s and 1.4 s, the second 1.4 times as wide: 1.96 times the ground, kept 1 / 1.96 as densely, so as
	# many blades in each.
	var ratio := float(far) / maxf(near, 1)
	_check("far rings: blades past the near tiles, thinning with the square of the distance", grass.get_ring_blade_count() > 1000 and bad == 0 and ratio > 0.7 and ratio < 1.4, [grass.get_ring_blade_count(), near, far, ratio, bad])
	# Sealed ground (WorldGround.plant_share_at: a survey's roads and roofs) is bare in the rings as in the near tiles.
	var sealed := GDScript.new()
	sealed.source_code = "extends WorldGround\nvar x := 0.0\nfunc _plant_share_at(p: Vector3) -> float:\n\treturn 0.0 if p.x < x else 1.0\n"
	sealed.reload()
	var town: WorldGround = sealed.new()
	town.x = c.x
	WorldContracts.set_ground(town)
	_fresh_rings()
	var on_road := 0
	var on_grass := 0
	for ch in grass.get_children(true):
		if ch is MultiMeshInstance3D and str(ch.name).begins_with("GrassRing"):
			var mm: MultiMesh = ch.multimesh
			for i in mm.instance_count:
				if mm.get_instance_custom_data(i).r > 0.0:
					var x: float = (ch.global_transform * mm.get_instance_transform(i).origin).x
					on_road += 1 if x < c.x - 0.6 else 0
					on_grass += 1 if x > c.x else 0
	WorldContracts.set_ground(null)
	_fresh_rings()
	_check("far rings: none on sealed ground", on_road == 0 and on_grass > 500, [on_road, on_grass])
	grass.far_rings = false
	grass.update_at(cam.global_position)
	_check("far rings off: none", grass.get_ring_blade_count() == 0 and grass.get_ring_tile_count() == 0, grass.get_ring_blade_count())
	grass.far_rings = true
	grass.update_at(cam.global_position)


# Every ring tile built anew at once (a rebuild replaces them within a budget a frame).
func _fresh_rings() -> void:
	grass.far_rings = false
	grass.update_at(cam.global_position)
	grass.far_rings = true
	grass.update_at(cam.global_position)


# The bamboo shot's grade (see above), by the paper's swatches (its section 4): the frames split at l = -1.2 (log10
# LMS) into a bright set (sky, lit cloud) and a dark set (foliage, sward), each moved to the clip's same set, a colour
# taking each set's transfer by its distance to that set (a Gaussian in standard deviations), so the warm horizon goes
# to the clip's sky and the grass to its grass rather than one transfer for both. Measured on 324 x 576 frames, sRGB
# in [0, 1] taken as linear RGB as the paper does: the clip, every 50th frame of r0001..r0751 (16 frames); the shot,
# its ungraded frame (GRASS_DIAG=nograde) at the commit that set these. Re-measure the shot's when its light changes
# (grade_stats.py prints them).
const GRADE_SPLIT := -1.2
const GRADE_SRC_MEAN := [Vector3(-0.7974, 0.0323, 0.0057), Vector3(-2.2642, 0.0585, -0.0063)]
const GRADE_SRC_STD := [Vector3(0.2163, 0.0312, 0.0046), Vector3(0.8173, 0.0994, 0.0105)]
const GRADE_REF_MEAN := [Vector3(-0.5754, -0.0398, -0.0185), Vector3(-2.6072, 0.1073, -0.0304)]
const GRADE_REF_STD := [Vector3(0.2785, 0.0564, 0.0087), Vector3(1.3493, 0.1535, 0.022)]

# The engine's ColorTransferGrade (modules/color_grade) with the constants above: its METHOD_REINHARD is this
# two-swatch transfer, reproducing the bench's own LUT exactly. Its default, distribution transfer (Pitie et al.
# 2005), fits from frames; the shot keeps the measured Reinhard look Paulo approved (round 16).
func _reference_grade() -> Texture3D:
	var g := ColorTransferGrade.new()
	g.method = ColorTransferGrade.METHOD_REINHARD
	g.reinhard_split = GRADE_SPLIT
	g.source_means = PackedVector3Array(GRADE_SRC_MEAN)
	g.source_deviations = PackedVector3Array(GRADE_SRC_STD)
	g.reference_means = PackedVector3Array(GRADE_REF_MEAN)
	g.reference_deviations = PackedVector3Array(GRADE_REF_STD)
	return g.get_lut()

func _hide_grass() -> void:
	grass.visible = false
	if under:
		under.visible = false


func _hide_cover() -> void:
	for n in find_children("*", "VegetationField3D", true, false):
		(n as Node3D).visible = false


func _no_trample() -> void:
	grass.trample_enabled = false
	if under:
		under.trample_enabled = false


func _no_view_facing() -> void:
	grass.view_facing = 0.0
	if under:
		under.view_facing = 0.0


func _hide_under() -> void:
	if under:
		under.visible = false


func _load_shots(p_path: String) -> bool:
	var f := FileAccess.open(p_path, FileAccess.READ)
	if f == null:
		push_error("--shots: cannot open %s" % p_path)
		return false
	if test or far_match or not clip.is_empty():
		push_error("--shots: not with --test, --far-match or --clip (one-run features)")
		return false
	_shot_cmd = {"raster": raster, "taa": get_viewport().use_taa, "spp": spp, "frames": frames, "out": out, "realtime": realtime, "time-frames": time_frames, "fg": frame_gen, "fg-mult": frame_gen_multiplier, "reflex": reflex_mode, "pt-scale": pt_scale, "time-frames-set": _time_frames_set, "walk": walk, "eye": eye}
	for a in OS.get_cmdline_user_args():
		for key in ["sr-preset", "rr-preset"]:
			if a.begins_with("--%s=" % key):
				_shot_cmd[key] = a.substr(key.length() + 3)
	var ln := 0
	while not f.eof_reached():
		var line := f.get_line().strip_edges()
		ln += 1
		if line == "" or line.begins_with("#"):
			continue
		var shot := {}
		for tok in line.split(" ", false):
			var kv := tok.trim_prefix("--").split("=", true, 1)
			if not tok.begins_with("--") or not GRASS_SHOT_KEYS.has(kv[0]):
				push_error("--shots: %s line %d: '%s' is not a shot key (%s); scene arguments go on the command line, one launch per scene" % [p_path, ln, tok, ", ".join(GRASS_SHOT_KEYS)])
				return false
			if kv[0] == "set":
				var sv := (kv[1] if kv.size() > 1 else "").split(":", true, 1)
				if sv.size() != 2 or not ProjectSettings.has_setting(sv[0]):
					push_error("--shots: %s line %d: '%s' needs --set=<existing setting>:<value>" % [p_path, ln, tok])
					return false
				var sets: Array = shot.get("set", [])
				sets.append(sv)
				shot["set"] = sets
				continue
			shot[kv[0]] = kv[1] if kv.size() > 1 else "1"
		if not shot.has("out") and out.is_empty():
			push_error("--shots: %s line %d needs --out" % [p_path, ln])
			return false
		_shots.append(shot)
	if _shots.is_empty():
		push_error("--shots: no shots in %s" % p_path)
		return false
	_apply_shot(_shots[0], 0)
	print("GRASS_SHOTS %d from %s" % [_shots.size(), p_path])
	print("GRASS_SHOT 1 of %d out=%s %s" % [_shots.size(), out, str(_shots[0])])
	return true


# Path traced shots go through DLSS at scale 1.0 (DLAA), as the fork ships them: Ray Reconstruction denoises only inside
# DLSS's upscale, and without it the engine traces with no denoiser at all (fireflies on alpha-cut leaves).
# Raster shots keep the viewport's own scaling. GRASS_DIAG=nodlss traces raw.
var _raster_scaling := Viewport.SCALING_3D_MODE_BILINEAR
var _raster_scale := 1.0


func _pt_scaling() -> void:
	if realtime > 0.0:
		return # --realtime: DLSS at its scale in both modes, set with the environment.
	if not raster and not OS.get_environment("GRASS_DIAG").contains("nodlss"):
		get_viewport().scaling_3d_mode = Viewport.SCALING_3D_MODE_DLSS
		get_viewport().scaling_3d_scale = pt_scale
	else:
		get_viewport().scaling_3d_mode = _raster_scaling
		get_viewport().scaling_3d_scale = _raster_scale


# rendering/vrs/mode is read once at startup for the root viewport; the bench follows a --set of it (launch or shot) so
# Adaptive and Disabled (no rate attachment at all) can be compared in one launch. rendering/vrs/adaptive_sensitivity
# is read every frame by the renderer (0 = all tiles at full rate, with the attachment still bound).
func _follow_vrs_mode() -> void:
	var m := int(ProjectSettings.get_setting("rendering/vrs/mode", 0))
	if get_viewport().vrs_mode != m:
		get_viewport().vrs_mode = m as Viewport.VRSMode
		print("GRASS_VRS mode %d" % m)


func _shot_leaf_pixels() -> void:
	var falling := find_child("LeafFall", true, false)
	if falling == null or falling.get("min_pixels") == null:
		return # Not made yet, no falling leaves in the scene, or an engine without min_pixels.
	if _leaf_pixels_own < 0.0:
		_leaf_pixels_own = falling.get("min_pixels")
	falling.set("min_pixels", _leaf_pixels if _leaf_pixels >= 0.0 else _leaf_pixels_own)


# A shot's render arguments over the command line's. p_from: the frame the shot's --frames count from.
func _apply_shot(p_shot: Dictionary, p_from: int) -> void:
	# Each shot's TIME from its index: its frames count the same however long earlier shots waited for the sky.
	# --hold keeps the TIME the last still stopped at, so the shot shows that still's moment.
	if not p_shot.has("hold"):
		_time_shot = _shot_i
		_bench_time(100.0 * _shot_i)
	_go = p_shot.has("go") or (OS.get_cmdline_user_args().has("--go") and not p_shot.has("hold"))
	if _go:
		Engine.time_scale = 1.0
	_leaf_pixels = float(p_shot.get("leaf-pixels", -1.0))
	_shot_leaf_pixels()
	raster = p_shot.has("raster") or bool(_shot_cmd["raster"])
	get_viewport().use_taa = p_shot.has("taa") or bool(_shot_cmd["taa"])
	spp = 1 if realtime > 0.0 else int(p_shot.get("spp", _shot_cmd["spp"]))
	var shot_frames := int(p_shot.get("frames", _shot_cmd["frames"]))
	if p_shot.has("hold") and not raster and realtime <= 0.0 and spp > HOLD_SPP_MAX:
		shot_frames *= ceili(float(spp) / HOLD_SPP_MAX)
		print("GRASS_HOLD_SPLIT %d samples a frame as %d frames of %d" % [spp, shot_frames, HOLD_SPP_MAX])
		spp = HOLD_SPP_MAX
	frames = p_from + shot_frames
	out = String(p_shot.get("out", _shot_cmd["out"]))
	# This shot's settings over the launch's: the previous shot's put back first.
	for k in _shot_set_saved:
		ProjectSettings.set_setting(k, _shot_set_saved[k])
	_shot_set_saved.clear()
	for sv in p_shot.get("set", []):
		_shot_set_saved[sv[0]] = ProjectSettings.get_setting(sv[0])
		ProjectSettings.set_setting(sv[0], str_to_var(sv[1]))
		if String(sv[0]).ends_with("sky/specialized_compute"):
			_sky_switched = true # it compiles on first use
	_follow_vrs_mode()
	get_viewport().texture_mipmap_bias = ProjectSettings.get_setting("rendering/textures/default_filters/texture_mipmap_bias") # The window reads it only once.
	_shot_hide(String(p_shot.get("hide", "")))
	_shot_parts_thin(float(p_shot.get("parts-thin", "-1")), p_shot.has("parts-off"))
	_shot_plant_shader(String(p_shot.get("plant-shader", "")))
	if realtime > 0.0:
		realtime = float(p_shot.get("realtime", _shot_cmd["realtime"]))
		get_viewport().scaling_3d_scale = realtime
		# --fg[=N] / --reflex=M per shot: frame generation and Reflex switch per frame, so off/on is one launch.
		frame_gen = p_shot.has("fg") or bool(_shot_cmd["fg"])
		var fg_mult := int(p_shot.get("fg", _shot_cmd["fg-mult"]))
		# A shot without --reflex runs with the launch's Reflex: once a shot set Reflex (or turned frame generation on,
		# which turns Reflex on by itself), later shots put it back (off when the launch set none), or a defaults shot
		# after them would run with Reflex's empty render queue and every CPU hitch would show in its frame times.
		var reflex := int(p_shot.get("reflex", _shot_cmd["reflex"]))
		if reflex >= 0 or frame_gen:
			_shot_reflex_touched = true
		elif _shot_reflex_touched:
			reflex = 0
		_frame_gen_params(2 if fg_mult == 1 else fg_mult, reflex)
		get_viewport().frame_generation = frame_gen
	time_frames = int(p_shot.get("time-frames", _shot_cmd["time-frames"]))
	_time_frames_set = p_shot.has("time-frames") or bool(_shot_cmd["time-frames-set"])
	walk = float(p_shot.get("walk", _shot_cmd["walk"]))
	if walk_home.is_finite():
		get_viewport().get_camera_3d().position = walk_home
		walk_home = Vector3.INF
	_set_eye(str(p_shot.get("eye", _shot_cmd["eye"])))
	pt_scale = float(p_shot.get("pt-scale", _shot_cmd["pt-scale"]))
	if _shot_i > 0:
		_apply_shot_scene(p_shot)
	_pt_scaling()


# --hide=A,B,... on a shot line (not the first: the scene is built after it): the nodes named A, B, ... or of class A, B,
# ... are hidden for that shot, so a pass's cost splits by what it draws (each shot against a shot hiding nothing).
# Names and classes are matched over the whole scene, internal children included (fields' own MultiMeshes follow
# their parent). Prints GRASS_HIDE with what it hid, so a name that matched nothing shows.
# --plant-shader=MODES on a later shot (see the header): the plants' own shaders edited for that shot, put back after it.
var _plant_shader_saved := {} # Shader -> its code


# --eye: the camera over the ground at a height and pitch, back where it was without one.
func _set_eye(p_eye: String) -> void:
	var cam := get_viewport().get_camera_3d()
	if eye_moved:
		cam.global_transform = eye_home
		eye_moved = false
	if p_eye.is_empty():
		return
	var at := p_eye.split_floats(":")
	eye_home = cam.global_transform
	eye_moved = true
	var ahead := -eye_home.basis.z
	ahead = Vector3(ahead.x, 0.0, ahead.z).normalized()
	var p := eye_home.origin + ahead * (at[2] if at.size() > 2 else 0.0)
	p.y = height(p.x, p.z) + at[0]
	var pitch := deg_to_rad(at[1] if at.size() > 1 else 0.0)
	cam.look_at_from_position(p, p + ahead * cos(pitch) + Vector3.DOWN * sin(pitch))
	print("GRASS_EYE at %s, %.2f m over the ground, %.1f degrees down" % [str(p), p.y - height(p.x, p.z), rad_to_deg(pitch)])


func _shot_plant_shader(p_modes: String) -> void:
	for sh: Shader in _plant_shader_saved:
		sh.code = _plant_shader_saved[sh]
	_plant_shader_saved.clear()
	if p_modes.is_empty():
		return
	var modes := p_modes.split(",", false)
	var shaders := {}
	for f in get_tree().root.find_children("*", "VegetationField3D", true, false):
		var b: Biome = f.get("biome")
		if b == null:
			continue
		for sp: PlantSpecies in b.species:
			if sp != null:
				for m in sp.get_meshes() + sp.get_near_meshes():
					_plant_shaders_of(m as ArrayMesh, shaders)
	var edited := {"rest": 0, "lean": 0, "filter": 0}
	for sh: Shader in shaders:
		var code := sh.code
		if modes.has("rest"):
			# plant_pose() for this frame and the last, and the tree leaves' flutter (tree_generator.cpp).
			var c := code.replace("vec3 pose = plant_pose(", "vec3 pose = rest_v; if (false) plant_pose(").replace("vec3 prev = plant_pose(", "vec3 prev = rest_v; if (false) plant_pose(")
			c = c.replace("float fs = INSTANCE_STATE_VALID ?", "float fs = true ? 0.0 : INSTANCE_STATE_VALID ?")
			edited["rest"] += int(c != code)
			code = c
		if modes.has("filter") and code.contains("float fs = INSTANCE_STATE_VALID"):
			# Tree leaves as before they were thin casters (docs/ideas/thin-shadow-casters.md, "Tree leaves").
			var c := code.replace("rt_thin_caster, ", "")
			edited["filter"] += int(c != code)
			code = c
		if modes.has("lean"):
			var from := code.find("void fragment()")
			var open := code.find("{", from)
			if from >= 0 and open >= 0:
				var depth := 0
				var end := open
				while end < code.length():
					if code[end] == "{":
						depth += 1
					elif code[end] == "}":
						depth -= 1
						if depth == 0:
							break
					end += 1
				code = code.substr(0, open) + "{\n\tALBEDO = vec3(0.05, 0.12, 0.03);\n}" + code.substr(end + 1)
				edited["lean"] += 1
		if code != sh.code:
			_plant_shader_saved[sh] = sh.code
			sh.code = code
	print("GRASS_PLANT_SHADER %s: %d plant shaders, rest edits %d, lean edits %d, filter edits %d" % [p_modes, shaders.size(), edited["rest"], edited["lean"], edited["filter"]])


func _plant_shaders_of(p_mesh: ArrayMesh, r_shaders: Dictionary) -> void:
	if p_mesh == null:
		return
	for i in p_mesh.get_surface_count():
		var mat := p_mesh.surface_get_material(i) as ShaderMaterial
		if mat != null and mat.shader != null and mat.shader.code.contains("void instance_state()"):
			r_shaders[mat.shader] = true
	for mm: MultiMesh in p_mesh.get_parts():
		_plant_shaders_of(mm.mesh as ArrayMesh, r_shaders)


# --parts-thin=K on a later shot: every vegetation mesh with instanced parts (bamboo twigs, tree shoots) keeps K of its
# part records per level of detail for that shot (RenderingServer.mesh_set_parts_thinning; the mesh's own value is put
# back after). For the parts' share of a pass's cost on the GPU, which the visible-primitive count does not show.
# --parts-off: the same meshes draw no parts at all for that shot (their own surfaces only: the culms without twigs).
var _parts_thin_saved := {} # mesh RID -> its own keep per level
var _parts_off_saved := {} # ArrayMesh -> its parts
func _shot_parts_thin(p_keep: float, p_off := false) -> void:
	for rid in _parts_thin_saved:
		RenderingServer.mesh_set_parts_thinning(rid, _parts_thin_saved[rid])
	_parts_thin_saved.clear()
	for am: ArrayMesh in _parts_off_saved:
		am.set_parts(_parts_off_saved[am])
	_parts_off_saved.clear()
	if p_off:
		for f in get_tree().root.find_children("*", "VegetationField3D", true, false):
			var bo: Biome = f.get("biome")
			if bo == null:
				continue
			for sp: PlantSpecies in bo.species:
				if sp == null:
					continue
				for m in sp.get_meshes() + sp.get_near_meshes():
					var am := m as ArrayMesh
					if am != null and not am.get_parts().is_empty() and not _parts_off_saved.has(am):
						_parts_off_saved[am] = am.get_parts()
						am.set_parts(Array([], TYPE_OBJECT, &"MultiMesh", null))
		print("GRASS_PARTS_OFF meshes=%d" % _parts_off_saved.size())
	if p_keep < 0.0:
		return
	var meshes := 0
	var records := 0
	for f in get_tree().root.find_children("*", "VegetationField3D", true, false):
		var b: Biome = f.get("biome")
		if b == null:
			continue
		for sp: PlantSpecies in b.species:
			if sp == null:
				continue
			var all: Array = sp.get_meshes() + sp.get_near_meshes()
			for m in all:
				var am := m as ArrayMesh
				if am == null or am.get_parts().is_empty() or _parts_thin_saved.has(am.get_rid()):
					continue
				_parts_thin_saved[am.get_rid()] = am.get_parts_thinning()
				RenderingServer.mesh_set_parts_thinning(am.get_rid(), p_keep)
				meshes += 1
				for mm: MultiMesh in am.get_parts():
					records += mm.instance_count
	print("GRASS_PARTS_THIN keep=%.3f meshes=%d part_records=%d" % [p_keep, meshes, records])


func _shot_hide(p_list: String) -> void:
	for n in _shot_hidden:
		if is_instance_valid(n):
			n.visible = true
	_shot_hidden.clear()
	if p_list.is_empty():
		return
	var want := p_list.split(",", false)
	var stack: Array[Node] = [get_tree().root]
	var hit := {}
	while not stack.is_empty():
		var n: Node = stack.pop_back()
		var key := ""
		if want.has(String(n.name)):
			key = String(n.name)
		elif want.has(n.get_class()):
			key = n.get_class()
		if key != "" and n is Node3D and (n as Node3D).visible:
			(n as Node3D).visible = false
			_shot_hidden.append(n)
			hit[key] = int(hit.get(key, 0)) + 1
			continue # its children follow it
		for c in n.get_children(true):
			stack.push_back(c)
	var parts: PackedStringArray = []
	for w in want:
		parts.append("%s:%d" % [w, int(hit.get(w, 0))])
	print("GRASS_HIDE ", " ".join(parts))


# A sky-params name: a shader parameter, or a property of the material itself (cloud_merged_march, which picks another shader).
func _sky_param(p_name: String) -> Variant:
	return _shot_sky.get(p_name) if p_name == "cloud_merged_march" else _shot_sky.get_shader_parameter(p_name)


func _set_sky_param(p_name: String, p_value: Variant) -> void:
	if p_name == "cloud_merged_march":
		if bool(_shot_sky.get(p_name)) != bool(p_value):
			_shot_sky.set(p_name, bool(p_value))
			_sky_switched = true
	else:
		_shot_sky.set_shader_parameter(p_name, p_value)


# After a switch to another sky shader: its pipelines compile on workers while the sky draws without them, so nothing is
# timed until they are in (600 s at most).
func _sky_shader_wait() -> void:
	var flag := RenderingServer.RENDERING_NOT_READY_PIPELINE_COMPILATION
	var t0 := Time.get_ticks_msec()
	for i in 4: # the switch reaches the renderer and asks for its pipelines
		await RenderingServer.frame_post_draw
	while (int(RenderingServer.get_rendering_not_ready_reasons()) & flag) != 0 and Time.get_ticks_msec() - t0 < 600000:
		await RenderingServer.frame_post_draw
	print("GRASS_SKY_SHADER ready after %.1f s" % ((Time.get_ticks_msec() - t0) / 1000.0))


# The shot's sky, weather map and DLSS presets (objects built with the scene, so from the second shot on).
func _apply_shot_scene(p_shot: Dictionary) -> void:
	var args := OS.get_cmdline_user_args()
	if _shot_sky:
		for k in _shot_sky_saved:
			_set_sky_param(k, _shot_sky_saved[k])
		_shot_sky_saved.clear()
		if p_shot.has("sky-params"):
			for pair in String(p_shot["sky-params"]).split(","):
				var nv := pair.split(":")
				_shot_sky_saved[nv[0]] = _sky_param(nv[0])
				_set_sky_param(nv[0], float(nv[1]))
	if _shot_wm:
		# cloud_cover is the weather map's (it pushes its own to the sky every update, and eases toward a new value):
		# set there and snapped, put back the same way for the next shot.
		var cover := -1.0
		if p_shot.has("sky-params"):
			for pair in String(p_shot["sky-params"]).split(","):
				if pair.begins_with("cloud_cover:"):
					cover = float(pair.split(":")[1])
		if _shot_cover_saved >= 0.0 and cover < 0.0:
			_shot_wm.cloud_cover = _shot_cover_saved
			_shot_cover_saved = -1.0
			_shot_wm.snap_to_settings()
		elif cover >= 0.0:
			if _shot_cover_saved < 0.0:
				_shot_cover_saved = _shot_wm.cloud_cover
			_shot_wm.cloud_cover = cover
			_shot_wm.snap_to_settings()
		_shot_wm.sky_view_table = not (p_shot.has("no-sky-view-table") or args.has("--no-sky-view-table"))
		_shot_wm.cloud_cell_mask = not (p_shot.has("no-cell-mask") or args.has("--no-cell-mask"))
		_shot_wm.cloud_sky_vis = not (p_shot.has("no-sky-vis") or args.has("--no-sky-vis"))
		_shot_wm.cloud_cell_table = not (p_shot.has("no-cell-table") or args.has("--no-cell-table"))
		_shot_wm.traced_haze = not (p_shot.has("no-haze") or args.has("--no-haze"))
	if Engine.has_singleton("Streamline"):
		var sl = Engine.get_singleton("Streamline")
		for kv in [["sr-preset", "STREAMLINE_PARAM_DLSS_PRESET"], ["rr-preset", "STREAMLINE_PARAM_DLSS_RR_PRESET"]]:
			var v := String(p_shot.get(kv[0], _shot_cmd.get(kv[0], "?")))
			sl.set_parameter(ClassDB.class_get_integer_constant("Streamline", kv[1]), v)
			print("DLSS_PRESET --%s=%s" % [kv[0], v])


func _next_shot() -> void:
	_shot_i += 1
	_apply_shot(_shots[_shot_i], n)
	if _shot_env != null:
		_shot_env.pathtracing_enabled = not raster
		_shot_env.pathtracing_samples_per_pixel = spp
	_pt_scaling()
	t_frames = 0
	print("GRASS_SHOT %d of %d out=%s %s" % [_shot_i + 1, _shots.size(), out, str(_shots[_shot_i])])
	set_process(true)


# --realtime: wall time of live frames. With --go the wind keeps moving, so captures, cages and refits run as in a game.
# --time-ci=TOL: a timed window that never set its frame count (--time-frames on the command line or the shot line)
# stops once its median is known to TOL (0.01 = 1%): from 64 frames, every 16, it stops when the median's 95%
# distribution-free interval (order statistics n/2 -+ 0.98 sqrt(n)) is within TOL of the median and the two halves'
# medians agree within 2 TOL (no trend left). The default window stays the maximum. Between-repeat drift in one launch
# (meadow 14 Dec: 9.7% across five "on" repeats) is far larger than what the frames past that point add (under 3%), so
# the time is better spent on interleaved repeats (Kalibera and Jones, "Rigorous Benchmarking in Reasonable Time",
# ISMM 2013: repeat at the level with the most variance). Spikes and p95 reads must keep a fixed --time-frames.
static func _timing_settled(p_ms: PackedFloat64Array, p_tol: float) -> bool:
	var n := p_ms.size()
	if p_tol <= 0.0 or n < 64 or n % 16 != 0:
		return false
	var s := p_ms.duplicate()
	s.sort()
	var m := s[n / 2]
	var h := 0.98 * sqrt(float(n))
	var lo := s[maxi(0, int(n / 2.0 - h))]
	var hi := s[mini(n - 1, int(ceil(n / 2.0 + h)))]
	var a := p_ms.slice(0, n / 2)
	var b := p_ms.slice(n / 2)
	a.sort()
	b.sort()
	return (hi - lo) * 0.5 < p_tol * m and absf(a[a.size() / 2] - b[b.size() / 2]) < 2.0 * p_tol * m


# The grass draws its far colour in views of its own for its first 145 frames or so. They share the sun's shadow map with
# the camera, so the far cascades are drawn anew each frame: 3.6 ms more a frame in the raster meadow (RTX 4090). Not
# waited for where a path traced frame takes seconds (BERLENGA_SKIP_GPU=2).
func _far_bake_wait() -> void:
	if OS.get_environment("BERLENGA_SKIP_GPU") == "2":
		return
	var waited := 0
	for field: GrassField3D in [grass, under, turf]:
		while field and field.get_children(true).any(func(n: Node) -> bool: return n.name.begins_with("FarColourBake")) and waited < 300:
			await RenderingServer.frame_post_draw
			waited += 1
	print("GRASS_FAR_BAKE_READY waited=%d" % waited)


# Nothing is timed while shaders still compile on workers: what waits for its fast shader draws with a slower one. Eight
# clear frames in a row, since one shader's first use can ask for the next; 300 s at most.
func _timing_shader_wait() -> void:
	var flag := RenderingServer.RENDERING_NOT_READY_PIPELINE_COMPILATION
	var t0 := Time.get_ticks_msec()
	var clear := 0
	while clear < 8 and Time.get_ticks_msec() - t0 < 300000:
		await RenderingServer.frame_post_draw
		clear = clear + 1 if (int(RenderingServer.get_rendering_not_ready_reasons()) & flag) == 0 else 0
	print("TIMING_SHADERS %s after %.1f s" % ["ready" if clear >= 8 else "NOT READY", (Time.get_ticks_msec() - t0) / 1000.0])


func _time_realtime() -> void:
	if _go:
		Engine.time_scale = 1.0
	if _sky_switched:
		await _sky_shader_wait()
		_sky_switched = false
		_sky_settled = false
	await _far_bake_wait()
	await _timing_shader_wait()
	# The weather sky's bakes first (WeatherMap3D.get_sky_not_ready_reasons(): without them the clouds cost about twice
	# as much, which put a warm-up into the first ~20 s of every timed window), then 64 frames for its reprojection
	# (16 at the 4x4 block, 64 at 8x8) and the radiance map's 16 bands to fill.
	if _shot_wm and is_instance_valid(_shot_wm):
		var waited := 0
		var reasons: PackedStringArray = _shot_wm.get_sky_not_ready_reasons()
		while not reasons.is_empty() and waited < 1800:
			await RenderingServer.frame_post_draw
			waited += 1
			reasons = _shot_wm.get_sky_not_ready_reasons()
		# The wait's length varies from launch to launch: the timed window's TIME starts at a fixed point after it.
		_bench_time(100.0 * _time_shot + 50.0)
		if waited > 0 or not _sky_settled:
			for i in 64:
				await RenderingServer.frame_post_draw
		print("GRASS_SKY_READY waited=%d settle=%d not_ready=%s" % [waited, 64 if waited > 0 or not _sky_settled else 0, str(reasons)])
		_t("sky_ready")
		_sky_settled = true
	var fg_start := _frame_gen_totals()
	var features_start := RenderingServer.get_perf_feature_counters()
	var ms := PackedFloat64Array()
	var world_start := _world_step_counts(self)
	var last := Time.get_ticks_usec()
	var tb: Vector3i = grass.get_tile_builds() if grass else Vector3i()
	var cam := get_viewport().get_camera_3d()
	var ahead := -cam.global_transform.basis.z
	ahead = Vector3(ahead.x, 0.0, ahead.z).normalized()
	if walk > 0.0:
		walk_home = cam.position
	for i in time_frames:
		if walk > 0.0:
			var p := walk_home + ahead * pingpong(walk * i, 3.0)
			cam.position = Vector3(p.x, walk_home.y + height(p.x, p.z) - height(walk_home.x, walk_home.z), p.z)
		await RenderingServer.frame_post_draw
		var now := Time.get_ticks_usec()
		ms.append((now - last) / 1000.0)
		last = now
		if grass and grass.get_tile_builds() != tb:
			print("GRASS_TILE_BUILDS frame %d: %s more (near, ring, shell), %.1f ms" % [i, str(grass.get_tile_builds() - tb), ms[ms.size() - 1]])
			tb = grass.get_tile_builds()
		if not _time_frames_set and _timing_settled(ms, time_ci):
			print("GRASS_TIME_CI settled at %d of %d frames (tol %.3f)" % [ms.size(), time_frames, time_ci])
			break
	# Every frame's time, in order: a pattern (every other frame slow, a run of slow frames) tells hitches apart.
	var each := PackedStringArray()
	for v in ms:
		each.append("%.1f" % v)
	print("GRASS_REALTIME_FRAMES " + " ".join(each))
	var sorted := ms.duplicate()
	sorted.sort()
	var mean := 0.0
	for v in ms:
		mean += v
	mean /= maxf(1.0, ms.size())
	var size := get_viewport().get_visible_rect().size
	var vp := get_viewport()
	print("GRASS_CLOCK ", "running" if Engine.time_scale > 0.0 else "stopped")
	Engine.time_scale = 0.0
	print("GRASS_REALTIME frames=%d scale=%.2f out=%dx%d fg=%s mean_ms=%.2f median_ms=%.2f p95_ms=%.2f dynamic_updated=%d dynamic_held=%d budget_limited=%d worst=%.2f" % [ms.size(), realtime, size.x, size.y, frame_gen, mean, sorted[sorted.size() / 2], sorted[mini(sorted.size() - 1, int(sorted.size() * 0.95))],
			vp.get_render_info(Viewport.RENDER_INFO_TYPE_VISIBLE, Viewport.RENDER_INFO_RT_DYNAMIC_UPDATED), vp.get_render_info(Viewport.RENDER_INFO_TYPE_VISIBLE, Viewport.RENDER_INFO_RT_DYNAMIC_HELD), vp.get_render_info(Viewport.RENDER_INFO_TYPE_VISIBLE, Viewport.RENDER_INFO_RT_DYNAMIC_BUDGET_LIMITED), sorted[sorted.size() - 1] if sorted.size() > 0 else 0.0])
	print(_frame_gen_report(frame_gen, mean, fg_start))
	print(_perf_features_report(features_start, ms.size()))
	for line in _world_step_report(self, world_start, ms.size()):
		print(line)

# --fg[=N]: DLSS frame generation at N x (2, 3 or 4 frames shown per rendered frame; 0 = the most the GPU allows; plain
# --fg is 2x). --reflex=M sets Reflex (0 off, 1 low latency, 2 low latency + boost) so a frame generation off run has
# the same latency baseline: frame generation turns Reflex on by itself.
static func _frame_gen_params(multiplier: int, reflex: int) -> void:
	if not Engine.has_singleton("Streamline"):
		return
	var sl = Engine.get_singleton("Streamline")
	if ClassDB.class_has_integer_constant("Streamline", "STREAMLINE_PARAM_DLSSG_MULTIPLIER"):
		sl.set_parameter(ClassDB.class_get_integer_constant("Streamline", "STREAMLINE_PARAM_DLSSG_MULTIPLIER"), multiplier)
	if reflex >= 0:
		sl.set_parameter(ClassDB.class_get_integer_constant("Streamline", "STREAMLINE_PARAM_REFLEX_MODE"), float(reflex))

# FG_REPORT, after the timed frames: rendered fps from the wall times, frames shown per rendered frame from DLSS-G
# (numFramesActuallyPresented), and Reflex's latency report (mean of its last 64 frames: simulation start to the GPU
# finishing the frame, and to the present returning). PC latency to the display needs FrameView on top.
# Running totals of frames DLSS-G presented and rendered frames (x, y), read before the timed frames.
static func _frame_gen_totals() -> Vector2i:
	if not Engine.has_singleton("Streamline"):
		return Vector2i()
	var st: Dictionary = Engine.get_singleton("Streamline").get_frame_generation_state()
	return Vector2i(int(st.get("presented_total", 0)), int(st.get("rendered_total", 0)))

# PERF_FEATURES, after the timed frames: what each speed-up did in the last frame (docs/ideas/perf-feature-audit.md).
# PERF_TOTALS count over the timed frames: rt_slot_resets near the frame count means the slots never last a frame.
const PERF_TOTALS := ["rt_slot_resets", "rt_slot_entries_reused", "rt_slot_entries_added", "rt_mm_jobs_sent_total", "rt_mm_job_frames_sent", "rt_cages_searched", "rt_budget_whole", "rt_plans", "rt_plans_on_workers", "async_groups", "async_beside", "async_early", "async_kept", "ground_searches_worker", "ground_searches_kept", "ground_searches_update", "ground_tiles_updates", "ground_tiles_hidden", "ground_ledge_searches", "water_light_sent", "water_light_kept", "far_shell_tiles", "far_shell_tiles_worker", "far_shell_tiles_waited", "grass_tiles", "grass_tiles_worker", "grass_tiles_waited", "cloud_bakes", "cloud_bakes_drawn", "cloud_bake_us",
		"shadow_views_total", "shadow_cascades_total", "shadow_near_layers_total", "shadow_near_layers_kept_total", "shadow_far_layers_total", "shadow_far_layers_kept_total", "shadow_turns_total", "shadow_turns_masked_total", "shadow_kept_movers_total", "lamp_layers_total", "lamp_layers_kept_total", "sky_frames_total", "sky_frames_rested", "sky_frames_hidden_due", "sky_frames_hidden_skipped", "buffer_reads", "buffer_reads_aside"]
static func _perf_features_report(start: Dictionary, frames: int) -> String:
	var parts := PackedStringArray(["PERF_FEATURES frames=%d" % frames])
	var now := RenderingServer.get_perf_feature_counters()
	for k in now:
		parts.append("%s=%d" % [k, now[k] - start.get(k, 0) if k in PERF_TOTALS else now[k]])
	return " ".join(parts)

# WORLD_STEP lines, after the timed frames: what the speed-ups of the leaves' and seeds' steps and of the rivers' place
# lookups did over those frames. p_start is _world_step_counts() before them.
#   moves near frames, physics_steps above it: moved once a frame, whatever the steps. together / groups near 4: the lanes
#   are full. refused / asked: places a river turned away by its outline; searched is what still costs a curve search.
static func _world_step_counts(root: Node) -> Dictionary:
	var counts := {}
	for kind in ["LeafFall3D", "SeedDown3D"]:
		if ClassDB.class_exists(kind) and ClassDB.class_has_method(kind, "get_step_counts"):
			for n in root.find_children("*", kind, true, false):
				counts[n.get_instance_id()] = n.get_step_counts()
	if ClassDB.class_exists("PhysXRiver3D") and ClassDB.class_has_method("PhysXRiver3D", "get_lookup_counts"):
		counts["rivers"] = ClassDB.class_call_static("PhysXRiver3D", "get_lookup_counts")
	return counts

static func _world_step_report(root: Node, start: Dictionary, frames: int) -> PackedStringArray:
	var lines := PackedStringArray()
	var per := 1.0 / maxf(1.0, frames)
	var now := _world_step_counts(root)
	for id in now:
		var d: Dictionary = now[id].duplicate()
		for k in ["moves", "physics_steps", "usec", "aloft_moved", "flown_together", "flown_groups", "flown_alone", "asked", "refused", "remembered", "found", "flood_asked", "flood_refused"]:
			if d.has(k):
				d[k] -= start.get(id, {}).get(k, 0)
		if id is String:
			var rivers := root.find_children("*", "PhysXRiver3D", true, false)
			var outlined := rivers.filter(func(r): return r.has_lookup_outline()).size()
			lines.append("WORLD_STEP rivers=%d with_outline=%d lookups_per_frame=%.0f refused=%.0f (%.1f%%) remembered=%.0f searched=%.0f found=%.0f" % [rivers.size(), outlined,
					d.asked * per, d.refused * per, 100.0 * d.refused / maxf(1.0, d.asked), d.remembered * per, (d.asked - d.refused - d.remembered) * per, d.found * per])
			if d.has("flood_asked"):
				lines.append("WORLD_STEP rivers flood_lookups_per_frame=%.0f refused=%.0f (%.1f%%) total=%d total_refused=%d" % [d.flood_asked * per, d.flood_refused * per, 100.0 * d.flood_refused / maxf(1.0, d.flood_asked),
						now[id].flood_asked, now[id].flood_refused])
			continue
		var n := instance_from_id(id)
		var line := "WORLD_STEP %s frames=%d moves=%d physics_steps=%d ms_per_frame=%.3f ms_per_move=%.3f moved_aloft_per_move=%.0f aloft=%d lying=%d" % [n.get_class(), frames, d.moves, d.physics_steps,
				d.usec * per / 1000.0, d.usec / 1000.0 / maxf(1.0, d.moves), d.aloft_moved / maxf(1.0, d.moves), d.aloft, d.lying]
		if d.has("lanes"):
			line += " lanes=%s together=%d groups=%d alone=%d" % [d.lanes, d.flown_together, d.flown_groups, d.flown_alone]
		lines.append(line)
	return lines

static func _frame_gen_report(frame_gen: bool, mean_ms: float, start: Vector2i = Vector2i()) -> String:
	var rendered_fps := 1000.0 / maxf(0.001, mean_ms)
	var multiplier := 1
	var presented := 1.0
	var status := -1
	var ui_tagged := false
	var ui_skip := ""
	var lat := {}
	var driver := ""
	if Engine.has_singleton("Streamline"):
		var sl = Engine.get_singleton("Streamline")
		var st: Dictionary = sl.get_frame_generation_state()
		driver = " driver_profile=%s driver_blocks=%s smooth_motion=%s smooth_motion_loaded=%s in_front=%s" % [
				st.get("driver_profile", "?"), st.get("driver_blocks", "?"), st.get("smooth_motion", "?"), st.get("smooth_motion_loaded", "?"), st.get("window_in_front", "?")]
		if st.get("active", false):
			multiplier = int(st.get("multiplier", 2))
			status = int(st.get("status", -1))
			ui_tagged = bool(st.get("ui_tagged", false))
			ui_skip = String(st.get("ui_skip", ""))
			# Shown frames per rendered frame over the timed span (running totals), not one poll's count.
			var rendered := int(st.get("rendered_total", 0)) - start.y
			if rendered > 0:
				presented = float(int(st.get("presented_total", 0)) - start.x) / rendered
			else:
				presented = maxf(1.0, float(st.get("presented", 1)))
		if sl.has_method("get_latency_report"):
			lat = sl.get_latency_report()
	return "FG_REPORT fg=%s multiplier=%d presented_per_frame=%.2f status=%d ui_tagged=%s ui_skip='%s' rendered_fps=%.1f shown_fps=%.1f latency_valid=%s sim_to_render_end_ms=%.2f sim_to_present_end_ms=%.2f reflex_gpu_frame_ms=%.2f" % [
			frame_gen, multiplier, presented, status, ui_tagged, ui_skip, rendered_fps, rendered_fps * presented, lat.get("valid", false),
			float(lat.get("sim_to_render_end_us", 0.0)) / 1000.0, float(lat.get("sim_to_present_end_us", 0.0)) / 1000.0, float(lat.get("gpu_frame_us", 0.0)) / 1000.0] + driver

# --raster-time[=N] (8): the viewport's GPU render time over N live frames (the wind moving), for raster A/Bs of the
# per-vertex work (docs/ideas/gpu-driven-plants.md). GRASS_RASTER_TIME: GPU median, wall median and min per frame
# (lavapipe's GPU timestamps are not usable: compare wall times there, it renders on the CPU).
func _time_raster() -> void:
	var vp := get_viewport().get_viewport_rid()
	RenderingServer.viewport_set_measure_render_time(vp, true)
	await RenderingServer.frame_post_draw
	await RenderingServer.frame_post_draw
	var gpu := PackedFloat64Array()
	var wall := PackedFloat64Array()
	var last := Time.get_ticks_usec()
	var features_start := RenderingServer.get_perf_feature_counters()
	var tb: Vector3i = grass.get_tile_builds() if grass else Vector3i()
	for i in raster_time:
		await RenderingServer.frame_post_draw
		var now := Time.get_ticks_usec()
		wall.append((now - last) / 1000.0)
		last = now
		if grass and grass.get_tile_builds() != tb:
			print("GRASS_TILE_BUILDS frame %d: %s more (near, ring, shell), %.1f ms" % [i, str(grass.get_tile_builds() - tb), wall[wall.size() - 1]])
			tb = grass.get_tile_builds()
		gpu.append(RenderingServer.viewport_get_measured_render_time_gpu(vp))
	gpu.sort()
	wall.sort()
	print("GRASS_RASTER_TIME frames=%d gpu_median_ms=%.2f wall_median_ms=%.1f wall_min_ms=%.1f" % [gpu.size(), gpu[gpu.size() / 2], wall[wall.size() / 2], wall[0]])
	print(_perf_features_report(features_start, raster_time))
	RenderingServer.viewport_set_measure_render_time(vp, false)

# --sr-preset=X / --rr-preset=X: the DLSS Super Resolution / Ray Reconstruction model preset ('?' = the driver's
# default, today transformer K for SR and D for RR); per-frame options, so set any time before the timed frames.
static func _dlss_presets(user_args: PackedStringArray) -> void:
	if not Engine.has_singleton("Streamline"):
		return
	var sl = Engine.get_singleton("Streamline")
	for a in user_args:
		for kv in [["--sr-preset=", "STREAMLINE_PARAM_DLSS_PRESET"], ["--rr-preset=", "STREAMLINE_PARAM_DLSS_RR_PRESET"]]:
			if a.begins_with(kv[0]):
				sl.set_parameter(ClassDB.class_get_integer_constant("Streamline", kv[1]), a.substr(kv[0].length()))
				print("DLSS_PRESET %s%s" % [kv[0], a.substr(kv[0].length())])


# Shader TIME from the bench's own clock (RenderingServer.set_shader_time(), fork): TIME-driven animation (wind, water,
# sky) then matches from launch to launch however many frames loading took. Older engines without it keep engine time.
static func _bench_time(p_seconds: float) -> void:
	if RenderingServer.has_method(&"set_shader_time"):
		RenderingServer.call(&"set_shader_time", p_seconds)
