---
title: "Trees"
weight: 70
group: "Terrain, rock and plants"
summary: "Sixty-two tree and shrub species grown by light competition, with stands, seasons, old trees and wind."
---

## Growth

- **Tree generator** (`TreeGenerator`: `preset`, `years`, `seed`): trees and woody shrubs grow bud by bud, competing for light, so the same settings always give the same tree. 36 species from Europe and eastern North America, each with its climate, slope and soil habitat (`apply_habitat`); aspen and poplar leaves tremble in the lightest air, hornbeam stems are fluted, sweet chestnut bark spirals round the bole with age, and wild cherry flowers white in April; aspen grows in clones whose stems share bark, form, leaf-out and autumn colour (species meta `clone_scale`), and stands place hornbeam and wild cherry under oaks, black poplar on floodplains and aspen in taiga burns.
- **Measured crowns** (`TreeGenerator.preset`, `forest_shade`): 37 species grow to the height, crown width, outline, crown base and leaf height measured on real trees, open-grown or in a stand, under sky light that falls through the crown layer by layer.

  ![Seven tree species grown in the open, raster](media/trees-species.jpg)

  *Tree generator: seven species grown in the open.*

- **Stand and open forms** (`forest_shade`, `forest_spacing`): trees grown in a closed stand shed their lower limbs to a long clear bole under a narrow crown; open-grown trees keep leaves down to their lower limbs.
- **Conifer crowns** (`crown_cone`): spruce, fir, larch, pine and hemlock keep their cone, with branches to the top.
- **Scanned bark** (`TreeGenerator.load_scan_set()`): fine bark and weathered wood detail from scans per species, over the generated colour and relief.
- **Scanned leaves** (`TreeGenerator.load_scan_set()`, `near_leaf_detail`): each leaf's outline is cut from a scan, hazel and maple leaves take a scanned lamina, one of several per blade, over the drawn venation, and leaves near the camera curve.

  ![An oak crown seen from below, left with generated leaf outlines, right with scanned ones, raster](media/trees-leaf-cards.jpg)

  *Scanned leaves: looking up into an oak crown, generated outlines on the left, scanned lobed oak leaves on the right.*

- **Crown self-shading** (`TreeGenerator.crown_occlusion`): in raster, the outer leaves of a crown shade its inner ones.
- **Stands** (`make_stand`, `make_woodland`): twenty-four stand types, from beech, oak-lime, riparian alder and subalpine larch to North American northern hardwood and pine-hemlock, plus managed coppice with standards, wood pasture and pollard rows (`STAND_COPPICE_STANDARDS`, `STAND_WOOD_PASTURE`, `STAND_POLLARD_ROW`), date palm oases (`STAND_DATE_OASIS`) beetle-killed spruce (`STAND_BEETLE_SPRUCE`), alder carr on stilt roots over moss tussocks (`STAND_ALDER_CARR`, `stilt_height`), old broken and leaning floodplain willows (`STAND_FLOODPLAIN_WILLOW`), beaver ponds with drowned snags that drain into meadows of standing dead trees (`STAND_BEAVER_POND`), deer-browsed wood (`STAND_DEER_WOOD`), old-growth beech (`STAND_OLD_GROWTH_BEECH`), with veteran giants over a pole layer, gaps where single giants fell and five times more deadwood lying than standing, and boreal taiga (`STAND_BOREAL_TAIGA`) with fire-scarred survivor pines, charred and cracked into blocks at their foot (`fire_scars`), and silver kelo snags and logs, bare to the soil with spiral grain (`kelo`). Each places canopy trees, trees in the gaps, saplings, shrubs under their shade and deadwood, and overlapping stands blend at their edges.
- **Pollards and coppice** (`cut_height`, `cut_cycle`, `cut_since`): trees cut back on a cycle regrow straight poles from a swollen, knobbly head or a ground stool; lapsed pollards carry big limbs. Coppice with standards is cut in straight-edged coupes in turn (`coupe_rotation`, `coupe_ages`), so neighbouring coupes stand at different ages, with rides along some edges (`ride_width`). Poles swell into collars and carry branch scars; coppice stools end in old rotted cuts under a callus lip, and their rods swell at the nodes.
- **Shrubs and hedges** (`stems`, `envelope`): many-stemmed shrubs, drawn up and thin under a canopy; hedges and topiary clipped to a box.
- **Field hedges** (`SHRUB_HEDGE`): hawthorn, blackthorn, hazel, field maple and dog rose as flailed 2 m hedge segments, with blossom and fruit in season; foliage grows in clumps with gaps and shaded undersides, and each grown-out shrub takes its own habit. Laid hedges (`SHRUB_LAID_HEDGE`, `FORM_LAID_HEDGE`): stems cut and laid over at 28 to 40 degrees between stakes every 45 cm, held by twisted hazel binders.
- **Gorse and broom** (`TreeGenerator.make_shrub_species()`): real spines, flowers and pods, flowering by season, in young, mature, old, thicket and cushion forms.
- **Mediterranean shrubs** (`TreeGenerator.make_shrub_species()`): gum rockrose, kermes oak and lentisk, with flowers, acorns and drupes as geometry.
- **Dwarf fan palm** (`PRESET_DWARF_FAN_PALM`): clumps of short fibrous trunks or stemless crowns, with pleated fan leaves on spiny stalks, a skirt of dead leaves, spring flower clusters and dates that ripen from green to red-brown.
- **Date palm** (`PRESET_DATE_PALM`): a tall trunk latticed with old leaf bases, arching feather fronds over a skirt of dead ones, offshoots at the foot of wild palms (cut on tended ones) and date bunches through the year; path tracing keeps every leaflet and date.
- **Stone pine** (`PRESET_STONE_PINE`): an umbrella crown on a clear bole, cones in three ages and plated red-brown bark.
- **Mediterranean trees** (`PRESET_HOLM_OAK`, `PRESET_WILD_OLIVE`, `PRESET_MARITIME_PINE`, `PRESET_CAROB`, `PRESET_CORK_OAK`; `cork_stripped_years`): holm oak and carob split low into dense domes, wild olive grows crooked stems from one stool, maritime pine runs onto a long clear bole with thick dark bark plates over deep furrows, dull red-brown only at the furrow floor, and cork oak carries thick cork plates or a stripped trunk that turns from orange to red-brown and darkens as new cork grows back.
- **Wind, bank and rock trees** (`wind_exposure`, `krummholz`, `ground_slope`, `bank_erosion`, `root_stone`, `cliff_angle`, `cliff_lean`, `cliff_dieback`): at the tree line, windward limbs die back and the rest turn downwind, and krummholz grows as low domed cushions stretched downwind on layered stems under a skin of needled shoots, cut at the snow surface; the tree line follows the growing season's mean temperature, as the alpine plants do; trees on stream banks and gorge sides lean their roots downhill, with eroded roots arching off the face; roots can drape over a boulder beside the stem; on cliffs a tree rooted in a crevice curves out and up from the face, roots running along its cracks and one side of the crown dying back over a strip of dead bark, with yew, Scots pine and hemlock taking the rock faces in their stands.
- **Clearings** (`mask_channel`): painted clearings and paths keep trees and shrubs out.

## Wood and leaves

- **Branch collars** (`junction_weld`): branches flare into their parent in a short collar with a bark ridge in the crotch. Limbs that would grow into thicker wood bend away or die back to it.

  ![A sycamore's limbs meeting its trunk, without and with the weld, raster](media/trees-junction.jpg)

  *Branch collars: the hard seam where each limb enters the trunk becomes a soft flare with the bark running through.*

- **Surface roots** (`root_flare`): buttress roots run out of the trunk flare, tapering as they sink into the soil, longer on shallow-rooted species.

  ![The foot of an oak with surface roots running into leaf litter, raster](media/trees-roots.jpg)

  *Surface roots: buttress roots spread from the trunk into the litter, with moss in the crotches between them.*

- **Bark** (`bark_relief`): a procedural bark per species from six families (smooth, furrowed, plated, scaly, flaking, papery), with displaced relief on near trunks for raster and path tracing. Smooth beech bark shows cross-stem creases, lenticel streaks and fine grain, and carries stemflow tracks, low algae and crust lichen.
- **Close-up bark** (`BarkDetail3D`: `density`, `detail_pixels`): loose bark as real pieces on trunks near the camera, by bark family: lifting plates on pines, small scales, flakes curling out at one end and torn strips of paper bark, with the inner bark showing on their undersides and broken edges.
- **Bark stories** (`bark_wounds`): frost ribs, lightning scars, deer stripping and resin runs on trunks; drying checks open as real splits and knots on lying logs.
- **Branch-scar chevrons** (`bark_chevrons`): living beech and birch carry dark chevrons below shed limbs, longer and flatter with age, black on birch.
- **Bark moss** (`moss_cover`): moss gathers at the foot of the stem and on the upper faces of limbs, thicker on rough bark and decayed wood, as real cushions with ragged margins near the camera.
- **Crown parts** (`fruit_cover`, `mistletoe`, `witches_brooms`): cones, catkins with bract scales, ash keys in bunches, and rowan and elder berries in dense corymbs on branching stalks in season; winter buds on shoot tips; mistletoe balls up to 0.8 m across on broadleaves, fir and pine, and witches' brooms as twig nests on birches and broom rust on silver fir.

  ![A rowan berry cluster among its leaves at about 0.6 m, raster](media/trees-rowan.jpg)

  *Crown parts: a rowan corymb hangs on branching red stalks among toothed, veined leaflets.*

- **Bark lichen** (`lichen_cover`): lichen on bark, placed by height, crown light, stem age and moss; beard lichens and oakmoss hang from and stand off crown twigs on near trees. 0 turns it off.

  ![An oak's bole without and with lichen, raster](media/trees-lichen.jpg)

  *Bark lichen: pale colonies gather on the upper bole and thin out toward the mossy foot.*

- **Climbers** (`climber`, `climber_cover`): ivy up the stem, clematis hanging from the limbs or honeysuckle twining round them, swaying with the tree. Old ivy has woody stems that thicken with the host's age and lie on the bark ridges, with unlobed adult leaves high on old stems.
- **Leaf shapes** (`TreeGenerator.get_leaf_form()`): simple, lobed, palmate and compound leaves per species, with the true outline as geometry; compound leaflets take a toothed, veined texture, and leaf undersides are paler.
- **Needles** (`needle_sprays`, `near_needle_range`, 30 m by default): real needles near the camera, crossed needle sprays beyond.
- **Near leaf detail** (`near_leaf_range`, 60 m by default): lobed and compound leaves are built for trees near the camera; further out each leaf is a simple leaf of the same area.
- **Seasons** (`season`): leaves come out, turn and fall by species from the shared season state; larch turns gold and goes bare, evergreens stay.

  ![Birch, beech, red maple and larch in July and November, raster](media/trees-seasons.jpg)

  *Seasons: by November the beech has turned, the maple and birch are bare and the larch is gold.*

- **Tree LODs** (`far_lod1`, `far_thinning`): far levels drop thin wood and thin out leaves, enlarging the rest so leaf area holds; leaves stay geometry at every level. Near leaves, wood and buds carry levels of their own, with every leaf in place. Trees of a stand share large draws, and each one changes form at its own distance. Far broadleaf meshes use the lighter leaf level, with about 60% fewer leaf vertices and the same path traced look at 60 m. Past a species' range, distant trees swap to light crown hulls of lobes that keep the crown's cover and colour; trees whose crowns break the skyline are never thinned, so ridgelines keep their silhouette (species meta `far_skyline`). Needle trees leave thin side shoots to the needles around them once too small to see, for less video memory and fewer triangles.

## Old trees and deadwood

- **Old trees** (`veteran`): basal hollows, rot holes, woodpecker holes, burls, epicormic shoots and snapped crowns on the clear bole, listed by `get_veteran_features()`.

  ![An oak's lower trunk at veteran 0 and 1, raster](media/trees-veteran.jpg)

  *Old trees: a basal hollow with a rounded lip, a rot hole, a brush of epicormic shoots and the edge of a burl.*

- **Deadwood** (`decay_class`, `fallen`, `bark_peel`, `uprooted`): standing dead trees, snapped tops, stumps and fallen logs in the five forestry decay classes. Bark comes away in plates by decay class, from the top of snags and the upper side of logs, baring grey or brown checked wood; peeled edges show the bark's thickness. Logs settle along the ground at every decay class, and fallen sticks lie as snapped, kinked pieces. Windthrown trees lie with their root plate on edge, its torn underside holding soil clods, stones and root stubs, the butt held off the ground.

  ![An oak snag without and with bark peel, raster](media/trees-bark-peel.jpg)

  *Bark peel: on a class 2 snag the bark has come away in plates from the upper stem, baring grey wood.*

- **Bark beetle kill** (`beetle_years`): spruce go from green attack, with boring dust on the lower stem and at the foot, to rust-red crowns and then grey snags, in fronts through the stand.
- **After fire** (`fire_years`): burnt stands recover by species: cork oak resprouts along its stem and limbs, holm oak from the root collar, and maritime pine and rockrose reseed on the ash bed, while the bark char fades over the years.
- **Forests that age** (`make_succession()`; TreeWind3D `report_windthrow`): after fire, windthrow or beetles, a stand regrows by stage from seedlings and pioneers through crowded poles to the mature stand and old growth with veterans, placed by the years since; storm and beetle kills mark where it starts again.
- **Forest edges** (`make_edge()`, `edge_open`; PlantSpecies `RULE_FOREST_EDGE`): a shrub mantle in front of the trees, and edge trees with low branches and crowns reaching toward the open, turned to face it.
- **Beaver work** (`beaver_cut`, `beaver_years`): stems gnawed to an hourglass, pencil-point stumps that resprout, and felled stems lying toward the water.
- **Flood marks** (`flood_height`, `flood_years`): floodplain trees carry a silt film up to the last high-water line, higher on the upstream face, with flood debris caught at the line.
- **Deer browse** (`browse`, `browse_height`, `browse_variants`): browsed saplings grow as low hedged bushes, and grown trees show a level browse line, following the deer pressure map.
- **Nurse logs** (`nurse_seedlings`, `nurse_stilt`): conifer seedlings root on rotting logs, and trees stand on stilt roots where their log rotted away, in spruce colonnades along a vanished log.
- **Lightning strikes** (`lightning_years`): a torn pale strip down the stem with bark and splinters thrown round the foot, greying and healing over the years; trees the weather's lightning strikes turn fresh-struck, then heal (`lightning_variants`).
- **Ice storms** (`ice_storm_years`, `STAND_ICE_STORM`): after an ice storm, trees show broken tops and stripped crowns by species, and birch bend over in arches; a northern hardwood stand carries the damage.
- **Broken limbs** (`limb_breakage`): snapped ends get a splintered fracture face and torn bark; storms break limbs on living trees, leaving some hanging.

  ![A winter oak limb, whole and snapped, raster](media/trees-broken-limb.jpg)

  *Broken limbs: the limb ends in a splintered break of pale wood with torn bark.*

- **Fungi** (`fungi_cover`): bracket fungi and mushroom tufts with stalks, caps and gills grow as geometry on old and dead wood, by host and decay class.
- **Fallen branches** (`fallen_branch`): shed limbs and sticks on the forest floor, from the stand's own trees.

## Wind and touch

- **Tree wind** (`TreeWind3D`, `TreeGenerator.rigged`): trees sway in the weather map's wind and gusts, each limb at its own frequency.
- **Storm damage** (`TreeWind3D.storm_enabled`): storm wind breaks limbs and throws trees by wood strength and root anchorage; they fall and break apart on landing.
- **Leaf flutter** (`leaf_flutter`): leaves flutter and twist on their stalks in the same wind as grass and plants.
- **Far wind** (`wind_range`, `lod_enabled`, `lod_pixel_error`, `budget_msec`): trees move in the wind out to 1 km, with far ones posed less often and with fewer limbs.
- **Colliders and touch** (`collision_enabled`, `touch_enabled`, `break_speed`): trunks and limbs collide near the camera; characters and vehicles push branches aside, and fast bodies snap thin ones off.
