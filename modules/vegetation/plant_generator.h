/**************************************************************************/
/*  plant_generator.h                                                     */
/**************************************************************************/
/*                         This file is part of:                          */
/*                                BERLENGA                                */
/*                          https://berlenga.dev                          */
/**************************************************************************/
/* Copyright (c) 2026-present Paulo Canilho and Berlenga contributors.    */
/*                                                                        */
/* This Source Code Form is subject to the terms of the Mozilla Public    */
/* License, v. 2.0. If a copy of the MPL was not distributed with this    */
/* file, You can obtain one at https://mozilla.org/MPL/2.0/.              */
/*                                                                        */
/* Portions Copyright (c) 2014-present Godot Engine contributors (see     */
/* AUTHORS.md) and (c) 2007-2014 Juan Linietsky, Ariel Manzur, under the  */
/* MIT license in LICENSE.txt.                                            */
/**************************************************************************/

#pragma once

#include "core/io/resource.h"
#include "core/math/random_pcg.h"
#include "core/templates/hash_map.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/material.h"
#include "scene/resources/mesh.h"

class ImporterMesh;

class PlantSpecies;

// Small plants for ground cover (docs/ideas/plant-generator.md), after Prusinkiewicz et al.,
// "The use of positional information in the modeling of plants" (2001): organs placed along
// axes by phyllotaxis, their size, angle and bend functions of their position; leaves, petals
// and stems are generalized cylinders swept along a turtle path with a parallel-transport frame.
class PlantGenerator : public Resource {
	GDCLASS(PlantGenerator, Resource);
	friend class TreeGenerator; // Its stands go through _set_cached.

public:
	static void free_shaders();
	static String shader_common_code(); // Wind, wetness and snow lines shared with the impostor shader.
	static Ref<ArrayMesh> make_impostor(const Ref<Mesh> &p_mesh, int p_frames = 8, int p_frame_size = 64);
	// Whether make_impostor() can read every surface's material (no material, BaseMaterial3D, the plant shader, or a
	// shader converted from BaseMaterial3D); a custom shader's look it cannot rebuild.
	static bool can_make_impostor(const Ref<Mesh> &p_mesh);
	// make_impostor() whose light is filtered over the leaves' spread of normals (a crown far off, seen as many
	// leaves to a pixel), for HLOD's tree impostors; the plain one keeps the vegetation fields' look.
	static Ref<ArrayMesh> make_impostor_filtered(const Ref<Mesh> &p_mesh, int p_frames, int p_frame_size, bool p_filtered_light, bool p_compressed = false);
	// Bakes the mesh's parts onto three crossed opacity-micromap planes, the path tracer's last level of the plant, and
	// sets them on the mesh (ArrayMesh.ray_planes, ray_planes_error). False when it has no parts or they can't be read.
	static bool add_ray_planes(const Ref<ArrayMesh> &p_mesh, int p_size = 256);
	// The level before the planes (step 5d of docs/ideas/mega-geometry-forest.md): the parts split into an OBB tree
	// (NVIDIA ommlod, as the RTX Mega Geometry forest demo cuts its plants) whose leaves, about five times p_error
	// across, are each baked onto three crossed planes; sets ArrayMesh.ray_cards and ray_cards_error. False when it has
	// no parts, they can't be read, or the cards would not trace under half of the parts' triangles.
	static bool add_ray_cards(const Ref<ArrayMesh> &p_mesh, float p_error, int p_atlas_size = 0);
	// Whether this run can path trace, and so whether add_ray_planes() and add_ray_cards() are worth their bake: Forward+
	// on a device that traces rays, or with no device at all (a headless bake for another computer).
	static bool wants_ray_proxies();
	static Dictionary get_bend_bounds(const Ref<Mesh> &p_mesh, float p_wind_speed = 0.0f);
	static float get_displacement_bound(const Ref<Mesh> &p_mesh);
	static constexpr float LEAN_MAX = 1.3f; // plant_pose(): the most a part turns about its foot (rad)
	static float get_part_lean(const Ref<Mesh> &p_part);
	// Works out what both bounds need of the mesh and keeps it as its metadata, so they never read the mesh back from
	// the GPU: from its surfaces' arrays while the caller still has them, else from one read here.
	static void prime_sway(const Ref<Mesh> &p_mesh, const TypedArray<Array> *p_arrays = nullptr);
	// Only what the bounds need, not the poses' boxes: it reads no material, so a worker may call it on a mesh it grew.
	static void prime_sway_front(const Ref<Mesh> &p_mesh, const TypedArray<Array> &p_arrays);
	// The boxes get_pose_aabb() answers from, from its surfaces' arrays (prime_sway() calls it) or its shadow mesh's, added
	// to what the mesh has.
	static void prime_pose_boxes(const Ref<Mesh> &p_mesh, const TypedArray<Array> &p_arrays);
	static AABB get_pose_aabb(const Ref<Mesh> &p_mesh, float p_distance = -1.0f);
	// How far the plant shader follows heaved and dented ground, in metres (plant_pose()): GroundSurface3D's deepest mud,
	// and a higher rim than a wheel or a dig throws up. The culling boxes allow for the same.
	static constexpr float GROUND_LIFT = 0.5f;
	static constexpr float GROUND_SINK = 3.0f;
	// Streamed pages for a plant mesh (geometry streaming on): its foliage hierarchy, with the leaf cards kept out of
	// the simplification and dropped by the card reduction's own rule while the material runs it.
	static void set_cluster_foliage(const Ref<Mesh> &p_mesh);
	// Tells the renderer from which distance the card reduction has shrunk away the cards each level of the mesh, its
	// shadow mesh and its parts drops, so those levels draw from there on (RenderingServer.mesh_surface_set_lod_drop_distances()).
	static void set_card_lod_distances(const Ref<Mesh> &p_mesh);
	static void add_impostors(const Ref<Resource> &p_species, float p_range, int p_frames = 8, int p_frame_size = 64);
	// Single leaves of climbers for TreeGenerator's vines (CLIMBER_* or PRESET_IVY): each lies in
	// local XZ, its base at the origin, pointing +Z, 1 m long, with the plant ShaderMaterial.
	enum Climber {
		CLIMBER_IVY,
		CLIMBER_CLEMATIS,
		CLIMBER_HONEYSUCKLE,
		CLIMBER_IVY_ADULT, // Ivy's adult, flowering shoots high on old stems: unlobed.
	};
	static Array make_climber_leaves(int p_climber, int p_variants = 4);
	enum Preset {
		PRESET_DANDELION,
		PRESET_PLANTAIN,
		PRESET_CLOVER,
		PRESET_FERN,
		PRESET_SEDGE,
		PRESET_DAISY,
		PRESET_BUTTERCUP,
		PRESET_NETTLE,
		PRESET_THISTLE,
		PRESET_YARROW,
		PRESET_DOCK,
		PRESET_COCKSFOOT,
		PRESET_TIMOTHY,
		PRESET_DRY_GRASS,
		PRESET_LEAF_LITTER,
		PRESET_MOSS,
		PRESET_BILBERRY,
		PRESET_BRACKEN,
		PRESET_BRAMBLE,
		PRESET_FOXGLOVE,
		PRESET_REED,
		PRESET_CATTAIL,
		PRESET_RUSH,
		PRESET_WATER_LILY,
		PRESET_NEEDLE_LITTER,
		PRESET_TWIGS,
		PRESET_WOOD_SORREL,
		PRESET_SEEDLING,
		PRESET_FEATHER_MOSS,
		PRESET_WOODRUFF,
		PRESET_WOOD_ANEMONE,
		PRESET_IVY,
		PRESET_HEATHER,
		PRESET_VIOLET,
		PRESET_HERB_ROBERT,
		PRESET_KNAPWEED,
		PRESET_SCABIOUS,
		PRESET_WILD_CARROT,
		PRESET_SORREL,
		// Woodland-floor mushrooms (docs/ideas/mushrooms.md): soil fungi, real geometry.
		PRESET_FLY_AGARIC,
		PRESET_CEP,
		PRESET_CHANTERELLE,
		PRESET_BRITTLEGILL,
		PRESET_CLOUDED_AGARIC,
		PRESET_HONEY_FUNGUS,
		// Plants between stones (docs/ideas/vegetation.md, "Plants between stones"): scree, river
		// gravels, shingle and rock cracks.
		PRESET_PARSLEY_FERN,
		PRESET_SPLEENWORT,
		PRESET_STONECROP,
		PRESET_SAXIFRAGE,
		PRESET_THRIFT,
		// Waterside and wet-stone plants (docs/ideas/vegetation.md, "Waterside and wet-stone plants").
		PRESET_MARSH_MARIGOLD,
		PRESET_MEADOWSWEET,
		PRESET_BUTTERBUR,
		PRESET_RIVER_MOSS,
		PRESET_LIVERWORT,
		// Bog and moor plants (docs/ideas/vegetation.md, "Bog and moor plants").
		PRESET_SPHAGNUM,
		PRESET_COTTONGRASS,
		PRESET_BOG_ASPHODEL,
		PRESET_SUNDEW,
		PRESET_MARRAM,
		PRESET_LYME_GRASS,
		PRESET_SEA_HOLLY,
		// Alpine and scree plants (plant_alpine.cpp).
		PRESET_MOSS_CAMPION,
		PRESET_PURPLE_SAXIFRAGE,
		PRESET_MOUNTAIN_AVENS,
		PRESET_ALPINE_SEDGE,
		PRESET_DWARF_WILLOW,
		PRESET_ALPINE_TOADFLAX,
		// Salt marsh and shingle plants (plant_saltmarsh.cpp).
		PRESET_GLASSWORT,
		PRESET_CORD_GRASS,
		PRESET_SEA_PURSLANE,
		PRESET_SEA_ASTER,
		PRESET_SEA_LAVENDER,
		PRESET_SEA_KALE,
		PRESET_SEA_CAMPION,
		PRESET_HORNED_POPPY,
		// Atlantic heath dwarf shrubs (plant_heath.cpp).
		PRESET_BELL_HEATHER,
		PRESET_CROSS_LEAVED_HEATH,
		PRESET_CROWBERRY,
		// Mediterranean scrub dwarf shrubs (plant_scrub.cpp).
		PRESET_ROSEMARY,
		PRESET_FRENCH_LAVENDER,
		PRESET_THYME,
		PRESET_SAGE_ROCKROSE,
		// Field margins (plant_margin.cpp).
		PRESET_CORN_POPPY,
		PRESET_CORNFLOWER,
		PRESET_MAYWEED,
		PRESET_COW_PARSLEY,
		PRESET_PINCUSHION_MOSS,
		PRESET_GROUND_IVY,
		PRESET_DRINN,
		PRESET_DESERT_ANNUALS,
		PRESET_SOIL_CRUST,
		// Burnt ground and regrowth (plant_burn.cpp).
		PRESET_FIREWEED,
		PRESET_FIRE_MOSS,
		PRESET_CHARRED_STEMS,
		PRESET_BURNT_TUSSOCK,
		PRESET_REINDEER_LICHEN, // Cladonia rangiferina / stellaris: pale branched cushions on dry boreal pine floors.
		PRESET_RASPBERRY, // Rubus idaeus: upright suckering canes of clearings and windthrows, pinnate leaves, red fruit.
		PRESET_GRAZED_LAWN, // A deer lawn: a dense mat of fine grasses grazed to 2-8 cm, the blade ends torn and drying.
		PRESET_ROOTED_SOD, // Boar rooting: turf clods torn up and flung over, roots up, the grass drying; slumping and greening by the season's "rooting_age".
		// Mounds (plant_mounds.cpp).
		PRESET_ANTHILL, // Lasius flavus: a grassed dome of fine soil in old pasture, crest to the east, fine turf and thyme, fresh workings.
		PRESET_WOOD_ANT_NEST, // Formica rufa group: a thatch dome of needles and twig bits on an earth bank, at sunny gaps in conifer woods.
		PRESET_MOLEHILL, // Talpa europaea: a heap of loose crumbly soil pushed up from a run; crusting, slumping and greening by the season's "mound_age".
		PRESET_LEAF_BANK, // A drift of fallen leaves the wind piled in a hollow or against a trunk, log or stone: the stand's litter heaped up to 20 cm.
		PRESET_COW_PAT, // A cattle dung pat: fresh and glossy, crusting, then broken and grassed through by the season's "dung_age".
		PRESET_HORSE_DUNG, // A pile of horse droppings (balls of coarse fibre): olive when fresh, paling and crumbling by "dung_age".
		PRESET_DEER_PELLETS, // A group of deer pellets: dark, glossy when fresh, dull and crumbling by "dung_age".
		PRESET_DUNG_ROUGH, // An ungrazed rough round old dung: rank, dark green grass two to four times the lawn's height, flowering.
		PRESET_FAIRY_RING_MUSHROOM, // Marasmius oreades: small buff caps with a broad boss on tough slender stalks, in a meadow fairy ring.
		PRESET_SHEET_WEB, // A money spider's (Linyphiidae) sheet web in the sward with its scaffold threads: seen only with dew or hoarfrost on it.
		PRESET_ORB_WEB, // A garden spider's orb web between two dry stems with its frame and anchor threads: seen only with dew or hoarfrost on it.
		PRESET_FLOOD_WRACK, // A flood's strand line along the high-water mark: silted straw, reed pieces, twigs and leaves; dries grey and breaks up by the season's "flood_age".
		PRESET_TURF_LIP, // The sod's lip over a cut bank or scarp: a root-bound turf slab overhanging the undercut soil, grass hanging over its edge, roots trailing from its underside.
		PRESET_BANK_ROOTS, // Fine roots of the sward and herbs bared on a cut bank or scarp face: a fibrous mat close under the top, thinning with depth, strands hanging off the undercut.
		PRESET_BANK_ROOTS_WOODY, // A tree's or shrub's roots bared on a cut bank near its crown: a few woody laterals out of the face, along and down it, branching to fine ends.
		PRESET_HAY_BALE, // A round hay bale lying on its side, 4 x 4 to 5 x 5 ft, the axis along +X: wound hay strands, spiral ends, twine bands (GrassField3D drops them along the windrows).
		PRESET_YORKSHIRE_FOG, // Holcus lanatus in flower: a soft grey-green tuft and culms 20 to 100 cm with dense panicles tinged purple to red, grey to pink in seed (by the season's forcing).
		PRESET_FALSE_OAT_GRASS, // Arrhenatherum elatius: the tall meadow's grass, culms 60 to 150 cm with a loose nodding shining panicle of large awned spikelets (June to September).
		PRESET_MEADOW_FOXTAIL, // Alopecurus pratensis: culms 30 to 90 cm with a soft cylindrical spike, grey-green then purple with anthers (April to June).
		PRESET_TUFTED_HAIR_GRASS, // Deschampsia cespitosa: a dense dark tussock under culms 50 to 150 cm with a wide airy panicle, silvery purple then golden straw into winter (damp ground).
		PRESET_OX_EYE_DAISY, // Leucanthemum vulgare: stems 20 to 70 cm, single white-rayed heads 25 to 50 mm on a yellow disc (May to September).
		PRESET_MEADOW_CRANESBILL, // Geranium pratense: stems 30 to 80 cm, pairs of violet-blue saucers 25 to 40 mm over palmate leaves; beaked fruits (June to September).
		PRESET_RED_CAMPION, // Silene dioica: stems 30 to 90 cm, loose clusters of rose-pink notched flowers 18 to 25 mm on reddish calyces (May to June).
		PRESET_ESPARTO, // Macrochloa (Stipa) tenacissima: a dense tussock of wiry rolled grey-green leaves 30 to 70 cm, much of it dead straw, culms to about 1 m with a narrow plumed panicle (spring). Semi-arid steppe.
		PRESET_THATCHING_GRASS, // Hyparrhenia hirta: a tuft of narrow grey-green leaves 20 to 40 cm under culms 30 to 100 cm carrying paired hairy racemes with dark bent awns; cures straw-red. Dry Mediterranean slopes.
		PRESET_BLUEBELL, // Hyacinthoides non-scripta: glossy strap leaves 20 to 45 cm, a scape 20 to 50 cm nodding at the top to one side with 4 to 16 narrow violet-blue bells 14 to 20 mm, tips curled back (April, May). Carpets deciduous woods.
		PRESET_WILD_GARLIC, // Allium ursinum (ramsons): two or three broad elliptic leaves 10 to 25 cm on stalks, a three-angled stem 10 to 45 cm under a loose umbel of 6 to 20 white starry flowers 12 to 20 mm (April to June). Carpets damp woods.
		PRESET_BAMBOO, // Phyllostachys edulis (moso, running bamboo): culms 9 to 13 m (to 20 m), 7 to 11 cm, swollen nodes with a ridge above, a groove (sulcus) above each branch, two branches a node from about the middle up, one dominant; lanceolate leaves 8 to 14 cm by 1 to 1.6 cm in fans of 2 to 5 at the branchlet tips. Evergreen groves.
		PRESET_JUTE_RASPBERRY, // Rubus corchorifolius (shan mei): an erect prickly shrub 1 to 3 m with simple ovate, sharply serrate leaves 5 to 12 cm (3-lobed on sterile shoots), white flowers February to April, red fruit 1 to 1.2 cm April to June. Sunny thickets and bamboo grove edges in east Asia.
		PRESET_SILVER_GRASS, // Miscanthus sinensis: a clump of 20 to 45 leafy culms 1.2 to 3 m with arching blades to 80 cm by 1.8 cm, the common tall grass of East Asian grasslands and their edges (Front. Plant Sci. 7:802, 2016). Its autumn plumes are not built yet.
		PRESET_MUGWORT, // Artemisia (A. vulgaris, A. indica): clonal stems 0.6 to 1.9 m with alternate pinnately cut leaves 3 to 10 cm by 1.8 to 8 cm, reduced and entire up the stem (Flora of North America). Meadows, banks and levees.
		PRESET_HORSETAIL, // Equisetum arvense, sterile summer shoots: a ribbed green stem 15 to 60 cm, 1 to 3 mm across, with 11 to 19 nodes, each with a toothed sheath and a whorl of about ten to twelve simple, spreading to drooping green branches (British pteridophytes DELTA; Malekpour Irde-Mousa 2021). Damp meadows, banks and field edges.
		PRESET_LOOSESTRIFE, // Lysimachia japonica: prostrate stems 7 to 15 (30) cm branching from the base, opposite broadly ovate leaves 1 to 2.5 cm on 2 to 5 mm stalks, solitary yellow flowers 5 to 8 mm in the axils (March, April; Flora of China). Lawns, levees and field edges.
		PRESET_CINQUEFOIL, // Potentilla freyniana: three-leaflet basal leaves 4 to 30 cm with their stalks, slender flowering stems 8 to 25 cm with pale yellow flowers 8 to 10 mm (March to June), stolons after flowering (Flora of China). Grassy banks.
		PRESET_PASPALUM, // Paspalum thunbergii: tufted culms 50 to 100 cm, linear blades 10 to 25 by 0.5 to 0.8 cm, 2 to 6 racemes 3 to 10 cm (May to October; Flora of China). Levees and roadsides.
		PRESET_YELLOW_SORREL, // Oxalis corniculata: several creeping stems rooting at the nodes, three obcordate leaflets 0.3 to 1.8 cm on stalks 1 to 8 cm, umbels of 1 to 5 bright yellow flowers, petals 6 to 8 mm (February to October; Flora of China).
		PRESET_GOLDENROD, // Solidago virgaurea subsp. asiatica: a stem 40 to 112 cm, 1.5 to 4.7 mm thick, leaves 6 to 13 by 1.8 to 5 cm, a spike of 9 to 230 yellow heads with 5 to 7 rays (August, September; Jang, Yang and Oh 2012).
		PRESET_BUSH_CLOVER, // Lespedeza pilosa: slender procumbent stems 60 to 100 cm, three-leaflet leaves, the end leaflet 1.5 to 2 by 1 to 1.5 cm, short axillary racemes of yellowish white flowers 7 to 8 mm (July to September; Flora of China).
		PRESET_NODDING_SEDGE, // Carex dimorpholepis, the paddy-levee sedge: a tussock of flat blades 3 to 10 mm wide, as long as the 30 to 90 cm culms or longer, so they arch over, and 4 to 10 cylindrical spikes 2.5 to 6 cm hanging on stalks to 5 cm (Flora of Pakistan; botanic.jp; Noda City). Paddy levees and wet ground.
		PRESET_CREEPING_WILLOW, // Salix repens of the dune slacks: stems creeping in the sand and rising 10 to 50 cm, small elliptic leaves 1 to 4.5 cm, grey-green and silky silver beneath (Stace 2019), catkins in April and May before the leaves.
		PRESET_MAX,
	};

	enum LeafShape {
		LEAF_LANCEOLATE, // Narrow, widest below the middle.
		LEAF_OVATE, // Egg-shaped.
		LEAF_ROUND, // Clover leaflet, buttercup petal.
		LEAF_LINEAR, // Grass and sedge blades.
		LEAF_SPATULATE, // Widest near the tip (daisy basal leaves, petals).
		LEAF_PALMATE, // Round with deep lobes (buttercup).
	};

	struct Leaf {
		LeafShape shape = LEAF_LANCEOLATE;
		float length = 0.1f;
		float width = 0.03f;
		float petiole = 0.0f; // Fraction of the length that is stalk.
		float fold = 0.2f; // Rise of the edges against the midrib, as a fraction of the width.
		float bend = 0.5f; // Downward curl along the length, radians over the whole leaf.
		float twist = 0.0f; // Radians over the whole leaf.
		int lobes = 0; // Lobes on each side (dandelion teeth, buttercup lobes).
		float lobe_depth = 0.0f;
		int segments = 10;
		bool round_lobes = false; // Rounded lobes (oak) instead of teeth pointing back.
		float cut = 0.0f; // Fraction of the length bitten or grazed off the tip: a torn, drying edge where it ends.
	};

	enum Venation {
		VENATION_PINNATE, // A midrib with secondaries (dandelion, daisy, fern pinnae).
		VENATION_PALMATE, // Several primaries from the base (buttercup).
		VENATION_PARALLEL, // Veins along the length (plantain, sedge, petals).
	};

	// What the leaf texture is baked from: the main leaf's outline and venation, its colours.
	struct LeafTexture {
		Leaf leaf;
		float aspect = 0.25f; // Width over length of that leaf.
		Venation venation = VENATION_PINNATE;
		int parallel_veins = 5;
		Color lamina = Color(0.12f, 0.3f, 0.07f);
		Color vein = Color(0.3f, 0.42f, 0.15f);
		float yellowing = 0.3f; // Dry, yellowed margins.
		float spots = 0.3f; // Small blemishes.
		float chevron = 0.0f; // Clover's pale V mark.
		Color base_tint = Color(0, 0, 0, 0); // Petals: a different colour towards the base (alpha: amount).
	};
	struct TextureSet {
		Ref<ImageTexture> albedo;
		Ref<ImageTexture> normal;
		Ref<ImageTexture> backlight;
		Color mean_albedo; // Linear, over the blade.
		Color mean_backlight; // The light it lets through as a share of its colour.
	};

private:
	struct Builder {
		PackedVector3Array verts;
		PackedVector3Array normals;
		PackedVector2Array uvs;
		PackedVector2Array uv2s; // x: wind weight (0 at the root, 1 at the tips), y: the organ's base, packed (generate()).
		float lean = 0.0f; // _level_lean(), for the levels of detail.
		PackedInt32Array organs; // Per vertex: the basal organ it belongs to (0: the plant as a whole).
		PackedColorArray colors; // Ambient occlusion guess, multiplies the albedo.
		PackedInt32Array indices;
		// The stems _add_stem() and _add_stem_along() built: their rings, for the stems' own distance levels (_feature_lods()).
		struct Tube {
			int first_vertex = 0;
			int rings = 0;
			int sides = 0;
			int first_index = 0;
			int index_count = 0;
		};
		LocalVector<Tube> tubes;
	};
	struct CardSurface {
		int surface = -1; // Index in the ImporterMesh.
		Array arrays;
		PackedFloat32Array custom; // Per vertex: card pivot xyz; w: length in mm + rank.
		Dictionary lods; // Error (mesh units) to the kept triangles.
		PackedVector3Array drops; // Per level that drops cards: its error, the distance the shader has shrunk them all by, the kept cards' error.
		// The one-triangle leaves' own vertices, after the surface's; source: the vertex each stands for.
		struct Added {
			LocalVector<int> source;
			PackedVector3Array verts;
			PackedVector3Array normals;
			PackedVector2Array uvs;
			PackedVector2Array uv2s;
			PackedColorArray colors;
		} added;
		float last_card_error = 0.0f; // The last level that drops cards, and its index count.
		int last_card_indices = 0;
	};
	static bool _card_triangle(const Builder &p_builder, const LocalVector<int> &p_tris, const LocalVector<int> &p_verts, int p_pivot, float p_max_error, float p_roll, CardSurface::Added &r_added, float &r_error);
	bool _card_lods(const Builder &p_builder, CardSurface &r_cards) const;
	struct CardBlades;
	// One way to draw every card of a surface, card by card, and how far each then lies from the card itself.
	struct CardDrawings {
		LocalVector<int> indices;
		LocalVector<int> start; // Each card's first index, and the end.
		LocalVector<float> errors; // Empty: no level draws them.
		void draw(uint32_t p_card, LocalVector<int> &r_out) const {
			for (int k = start[p_card]; k < start[p_card + 1]; k++) {
				r_out.push_back(indices[k]);
			}
		}
	};
	static int _card_row_lods(const CardBlades &p_blades, int p_indices, float p_until, const CardDrawings &p_flat, float p_flat_from, const CardDrawings &p_one, CardSurface &r_cards);
	static Ref<ArrayMesh> _ray_proxy(const Ref<ImporterMesh> &p_mesh, float &r_feature_size);
	static Dictionary _feature_lods(Array &r_arrays, const LocalVector<Builder::Tube> &p_tubes, float p_lean);
	static void _texture_tangents(Array &r_arrays, const Dictionary &p_lods = Dictionary());
	static bool _has_normal_map(const Ref<Material> &p_material);
	Vector2 _wind_bend() const;
	float _stiffness() const;
	float _level_lean() const;
	// Shadow-only levels for the mesh's shadow mesh (leaves and stems merged sideways to the shadow texel).
	static Ref<ArrayMesh> _shadow_texel_mesh(const Ref<ImporterMesh> &p_im, const Ref<ArrayMesh> &p_mesh);
		enum Surface {
		SURFACE_LEAF,
		SURFACE_STEM,
		SURFACE_PETAL,
		SURFACE_CENTRE,
		SURFACE_MAX,
	};

	Preset preset = PRESET_DANDELION;
	int seed = 0;
	float size = 1.0f;
	bool lods = true;
	bool ray_proxies = true;
	Color leaf_color = Color(0.12f, 0.3f, 0.07f);
	Color petal_color = Color(1.0f, 0.78f, 0.05f);
	Color centre_color = Color(0.95f, 0.65f, 0.05f);
	Color stem_color = Color(0.2f, 0.36f, 0.1f);

	Builder builders[SURFACE_MAX];
	RandomPCG rng;
	float plant_height = 0.0f;
	float bank_face = 1.3f; // PRESET_BANK_ROOTS*: the bank face's angle the roots are grown on (radians from level).
	// Basal organs (a frond, a cane, a tiller, a rosette leaf): everything added after an organ that
	// starts on the ground belongs to it, until the next one. The shader bends each organ about its
	// own base (bracken fronds and bramble canes rise from a rhizome or crown, not the plant's origin).
	int organ = 0;
	LocalVector<Vector3> organ_bases;
	void _begin_organ(const Vector3 &p_origin);
	void _tag_organ(Builder &p_builder) const;

	float _rand(float p_from, float p_to) { return Math::lerp(p_from, p_to, rng.randf()); }
	float _gauss() { return rng.randfn(0.0f, 1.0f); } // A standard normal draw.
	static float _leaf_width(const Leaf &p_leaf, float p_t);
	void _add_leaf(Surface p_surface, const Transform3D &p_base, const Leaf &p_leaf, float p_wind_base, float p_ao = 1.0f, const Color &p_tint = Color(1, 1, 1));
	LocalVector<Transform3D> _stem_frames(const Transform3D &p_base, float p_length, float p_bend, int p_segments) const;
	Transform3D _frame_at(const LocalVector<Transform3D> &p_frames, float p_s) const;
	void _add_stem_along(const LocalVector<Transform3D> &p_frames, float p_r0, float p_r1, float p_wind_base, Surface p_surface = SURFACE_STEM);
	void _add_grass_tuft(int p_blades, float p_length_min, float p_length_max, float p_width_min, float p_width_max, float p_spread);
	// A part hung on a stem takes the stem's weight where it attaches, all of it (-1: its own, from its base weight to 1
	// at its tip): the main bend turns every vertex about the organ's foot by lean times weight, so a part whose
	// weight differs from its stem's at the joint comes off it, and one whose weight rises along it is drawn out. A
	// child takes its parent's motion at the joint (Pivot Painter 2, SpeedTree); its own flutter comes on top.
	float wind_joint = -1.0f;
	float _wind_weight(float p_base, float p_t) const {
		return wind_joint >= 0.0f ? wind_joint : MIN(1.0f, p_base + (1.0f - p_base) * p_t);
	}
	Transform3D _add_stem(const Transform3D &p_base, float p_length, float p_r0, float p_r1, float p_bend, int p_segments, float p_wind_base, Surface p_surface = SURFACE_STEM);
	void _add_head(Surface p_surface, const Transform3D &p_base, float p_radius, float p_height, const Color &p_tint = Color(1, 1, 1), int p_rings = 4, int p_sectors = 10);
	void _add_ray_flower(const Transform3D &p_top, float p_radius, int p_rays, const Leaf &p_petal);
	void _add_vogel_head(const Transform3D &p_top, float p_radius, int p_florets, const Leaf &p_floret);
	void _add_cup_flower(const Transform3D &p_top, float p_radius);

	void _build_stand_litter(float p_layers = 1.3f, float p_lift = 0.0f);
	void _add_twig_ends(int p_count, float p_lift);
	void _build_dandelion();
	void _build_plantain();
	void _build_clover();
	void _build_fern();
	void _build_sedge();
	void _build_daisy();
	void _build_buttercup();
	void _build_nettle();
	void _build_thistle();
	void _build_yarrow();
	void _build_dock();
	void _build_cocksfoot();
	void _build_timothy();
	void _build_yorkshire_fog();
	void _build_false_oat_grass();
	void _build_meadow_foxtail();
	void _build_tufted_hair_grass();
	bool _heading() const;
	void _build_ox_eye_daisy();
	void _build_meadow_cranesbill();
	void _build_red_campion();
	LocalVector<Transform3D> _tall_herb_stem(const Transform3D &p_base, float p_len, float p_r0, int p_leaves, bool p_opposite, const Leaf &p_leaf, int p_heads, float p_stalk);
	void _add_spikelet(const Vector3 &p_at, const Vector3 &p_dir, const Vector3 &p_side, float p_length, float p_width, const Color &p_tint);
	void _build_dry_grass();
	void _build_leaf_litter();
	void _build_ground_ivy();
	void _build_drinn();
	void _build_esparto();
	void _build_thatching_grass();
	void _build_desert_annuals();
	void _build_soil_crust();
	// Burnt ground (plant_burn.cpp): the season's "burn_age" sets each one's stage.
	float _burn_age() const;
	float _browse() const; // Deer browsing pressure from the season's "browse" (0..1), 0 without.
	float _rooting_age() const; // Years since boar rooting, from the season's "rooting_age"; a month without.
	void _build_rooted_sod();
	void _lump_since(int p_from, const Vector3 &p_centre, float p_radius, float p_amount);
	float _mound_age() const; // Years since a molehill was thrown up, from the season's "mound_age"; a fortnight without.
	void _build_anthill();
	void _build_wood_ant_nest();
	void _build_molehill();
	void _build_leaf_bank();
	float _dung_age() const; // Years since the dung was dropped, from the season's "dung_age"; three days without.
	void _build_cow_pat();
	float _flood_age() const; // Years since the flood's peak, from the season's "flood_age"; about ten days without.
	void _build_flood_wrack();
	void _build_turf_lip();
	void _build_bank_roots(bool p_woody);
	void _build_hay_bale();
	void _add_root_path(const LocalVector<Vector3> &p_points, const LocalVector<float> &p_radii, const LocalVector<float> &p_wind);
	void _build_horse_dung();
	void _build_deer_pellets();
	void _build_dung_rough();
	void _add_silk_line(const Vector3 &p_from, const Vector3 &p_to, float p_wind_from, float p_wind_to);
	void _build_sheet_web();
	void _build_orb_web();
	float silk_orb[4] = { 0.0f, 0.0f, 0.0f, 0.0f }; // The orb web built last: radius, spiral spacing (m), radials, the sector left open (turns).
	// A fallen leaf's spot on a litter card: on its disc (0.13 m), or over the leaf bank's heap (litter_heap) with the
	// heap's normal in r_up. The same random draws either way, so flat cards keep their seeds.
	Vector3 _litter_spot(float p_lift, Vector3 &r_up);
	void _tint_since(Surface p_surface, int p_from, const Color &p_tint);
	void _build_fireweed();
	void _build_fire_moss();
	void _build_reindeer_lichen();
	void _build_raspberry();
	void _build_jute_raspberry();
	void _build_silver_grass();
	void _build_mugwort();
	void _build_horsetail();
	void _build_loosestrife();
	void _build_cinquefoil();
	void _build_paspalum();
	void _build_yellow_sorrel();
	void _build_goldenrod();
	void _build_bush_clover();
	void _build_nodding_sedge();
	void _add_star_flower(const Transform3D &p_top, int p_petals, float p_length, float p_width, float p_wind, float p_cup = 0.3f);
	void _build_grazed_lawn();
	void _build_charred_stems();
	void _build_burnt_tussock();
	void _build_moss();
	void _build_bilberry();
	void _build_bracken();
	void _build_bramble();
	void _build_foxglove();
	void _build_reed();
	void _build_cattail();
	void _build_rush();
	void _build_water_lily();
	void _build_needle_litter();
	void _build_twigs();
	void _build_wood_sorrel();
	void _build_seedling();
	void _build_violet();
	void _build_herb_robert();
	void _build_knapweed();
	void _build_scabious();
	void _build_wild_carrot();
	void _build_sorrel();
	void _build_parsley_fern();
	void _build_spleenwort();
	void _build_stonecrop();
	void _build_saxifrage();
	void _build_thrift();
	// Waterside plants (plant_waterside.cpp).
	// A broad, round blade as a disc (big leaves: the strip of _add_leaf cannot droop and wave).
	// Frame: z from the stalk's top along the blade, y its upper face; the stalk meets it in the
	// sinus between the basal lobes. p_cleft: half-angle of the sinus (radians).
	void _add_disc_leaf(const Transform3D &p_at, float p_radius, float p_cleft, float p_droop, float p_wave, int p_teeth, float p_wind_base, int p_rings, int p_sectors, float p_saw = 0.035f);
	void _build_marsh_marigold();
	void _build_meadowsweet();
	void _build_butterbur();
	void _build_river_moss();
	void _build_liverwort();
	// Bog plants (plant_bog.cpp); sphagnum hummocks are _build_moss().
	void _build_cottongrass();
	void _build_bog_asphodel();
	void _build_sundew();
	void _add_dune_spike(const Transform3D &p_top, float p_length, float p_radius);
	void _build_marram();
	void _build_lyme_grass();
	void _build_sea_holly();
	// Alpine and scree plants (plant_alpine.cpp).
	void _build_moss_campion();
	void _build_purple_saxifrage();
	void _build_mountain_avens();
	void _build_alpine_sedge();
	void _build_dwarf_willow();
	void _build_creeping_willow();
	void _build_alpine_toadflax();
	// Salt marsh and shingle plants (plant_saltmarsh.cpp).
	void _build_glasswort();
	void _build_cord_grass();
	void _build_sea_purslane();
	void _build_sea_aster();
	void _build_sea_lavender();
	void _build_sea_kale();
	void _build_sea_campion();
	void _build_horned_poppy();
	// Field margins (plant_margin.cpp).
	void _build_corn_poppy();
	void _build_cornflower();
	void _build_mayweed();
	void _build_cow_parsley();
	// Atlantic heath (plant_heath.cpp).
	void _build_bell_heather();
	void _build_cross_leaved_heath();
	void _build_crowberry();
	// Mediterranean scrub (plant_scrub.cpp).
	void _build_rosemary();
	void _build_french_lavender();
	void _build_thyme();
	void _build_sage_rockrose();
	template <typename F>
	void _scrub_mound(float p_r, float p_h, int p_stems, float p_stem_r, float p_twig_len, float p_twig_step, float p_rise_min, F p_twig);
	void _add_seedling_leaf(const Transform3D &p_at, int p_kind, int p_count, float p_depth, float p_half_width, float p_size, float p_t);
	void _build_woodruff();
	void _build_wood_anemone();
	void _build_bluebell();
	void _build_wild_garlic();
	void _build_bamboo();
	void _bamboo_leaf_fan(const Transform3D &p_tip, const Vector3 &p_out, float p_size, int p_min = 2, int p_max = 4);
	void _bamboo_twig(const Transform3D &p_tb, const Vector3 &p_td, const Vector3 &p_side, float p_tl, float p_u, const Vector3 &p_out, const Vector3 &p_branch_y);
	void _add_culm(const LocalVector<Transform3D> &p_rings, const LocalVector<Vector3> &p_shape, int p_sides, float p_height);
	void _build_ivy();
	void _build_heather();
	void _add_pad(const Vector3 &p_centre, float p_radius, float p_heading);

	// Mushrooms (plant_mushroom.cpp): each part a surface of revolution of a profile (Desbenoit et
	// al. 2004), gills as fins under the cap.
	struct MushroomForm {
		float cap_r = 0.04f; // Cap radius (m).
		float cap_h = 0.025f; // Rise of the cap's top above its margin.
		float cap_thick = 0.012f; // Flesh at the centre.
		float dome = 0.6f; // Profile exponent: higher is a rounder, fuller dome.
		float funnel = 0.0f; // Centre sunk below the margin (chanterelle), fraction of cap_h.
		float umbo = 0.0f; // A boss at the centre, fraction of cap_h.
		float curl = 0.0f; // Margin turned down and in (m).
		float wave = 0.0f; // Wavy margin, fraction of the radius.
		int wave_k = 5;
		int gills = 40; // Long gills; short ones between.
		float gill_depth = 0.006f;
		float decurrent = 0.0f; // How far the gills run down the stalk (m).
		float tube_depth = 0.0f; // > 0: a tube layer (pores) instead of gills.
		float stalk_h = 0.06f;
		float stalk_r = 0.006f; // At the top.
		float stalk_base = 1.0f; // Radius at the base over the top's.
		float bulb = 0.0f; // Extra radius of a basal bulb, over the top radius.
		int volva = 0; // Rims round the bulb (fly agaric).
		float ring = 0.0f; // Ring height on the stalk (fraction), 0: none.
		float ring_w = 0.0f; // Ring skirt width (m).
		int warts = 0;
		float wart_r = 0.004f;
		float scales = 0.0f; // Dark scales on the cap (honey fungus), 0 to 1.
		Color stalk_foot = Color(1, 1, 1); // Stalk tint at its foot (honey fungus darkens to brown).
		Color ring_tint = Color(1, 1, 1); // The ring's tint.
		float stalk_wave = 0.0f; // Sideways sway of the stalk's axis (rad over its length), fused tufts.
		Color cap_centre = Color(1, 1, 1); // Tint at the centre against the margin.
		Color cap_margin = Color(1, 1, 1);
		float cap_fade = 0.0f; // How far the centre colour reaches out (0: the margin colour from mid-cap).
		float fibrils = 0.0f; // Radial innate fibrils: darker streaks running out from the centre (0: none).
		float moist_band = 0.0f; // Hygrophanous: a darker, wetter-looking band inside the margin as the cap dries from the centre.
	};
	MushroomForm _mushroom_form(float p_age);
	void _build_mushrooms();
	void _add_mushroom(const Transform3D &p_base, const MushroomForm &p_form, float p_tilt, float p_tilt_dir);
	void _add_lathe(Surface p_surface, const LocalVector<Transform3D> &p_frames, const LocalVector<Vector2> &p_rz, const LocalVector<Color> &p_tint, int p_sectors, float p_wave, int p_wave_k, float p_wave_phase, float p_wave_from);

	static Ref<Shader> shaders[3]; // Plants (textured or plain) and silk, shared by every generated plant; instanced parts (made when used).
	static Ref<Shader> impostor_shader; // plant_impostor.cpp.
	static Ref<Shader> impostor_shader_filtered; // plant_impostor.cpp: with filtered light.
	static Ref<Shader> ray_planes_shader; // plant_impostor.cpp: add_ray_planes()' material.
	static Ref<Shader> _ray_planes_shader();
	static Ref<ShaderMaterial> _ray_proxy_material(const Ref<Mesh> &p_leaves, float p_tint, bool p_back, int p_width, int p_height, const Vector<uint8_t> &p_albedo, const Vector<uint8_t> &p_normal, const Vector<uint8_t> &p_back_data);
	static Ref<Shader> _impostor_shader(bool p_filtered_light = false);
	static Ref<Shader> _plant_shader(bool p_silk = false, bool p_parts = false);
	Ref<ShaderMaterial> _silk_material() const;
	Ref<ShaderMaterial> _material(const Color &p_color, float p_roughness, bool p_backlight) const;
	Ref<ShaderMaterial> _textured_material(const TextureSet &p_set, float p_roughness) const;
	static void _set_thin_light(const Ref<ShaderMaterial> &p_material, const Color &p_albedo, const Color &p_backlight);
	bool textures = true;
	int texture_size = 256;
	float leaf_wear = 0.5f;
	Array litter_leaves; // Leaf litter: the stand's fallen leaves (forms with share and colour); empty: generic.
	Vector3 litter_heap; // A leaf bank's heap: half length (x), half width (z), height (y); zero: a flat card.
	float litter_deposit = 1.0f; // Litter: layers of leaves or needles over the card's own (> 1: the near-camera card, leaf on leaf).
	uint32_t leaf_serial = 0; // Counts the leaves of a plant: their wear draws from it, not from rng.
	// Flowering through the year (docs/ideas/vegetation-seasons.md, step 2): the season's degree days
	// (forcing, base 5 C, from 1 January) and day; -1 without a season. Each flowering stem draws
	// its own place in the population's flowering from bloom_serial, not from rng.
	Dictionary season;
	float bloom_forcing = -1.0f;
	int bloom_day = 0;
	uint32_t bloom_serial = 0;
	enum Bloom {
		BLOOM_NONE, // Not yet flowering (leaves only), or the seed head has gone.
		BLOOM_FLOWER,
		BLOOM_SEED,
	};
	struct Phenology {
		float onset = 0.0f; // Degree days to the first flowers.
		float end = 0.0f; // Degree days to the last.
		float hold = -1.0f; // Degree days the seed heads stand after flowering; -1: through winter.
		bool flush = true; // One flush (each head in turn); false: flowering on and off through the window.
	};
	static bool _phenology(Preset p_preset, Phenology &r_phenology);
	static Bloom _bloom_stage(Preset p_preset, float p_forcing, int p_day, float p_u, float p_u2, float *r_progress, float *r_dead = nullptr);
	struct FrondSeason {
		float unfurl = 1.0f; // This year's fronds: 0 none yet, 0..1 croziers unrolling, 1 full.
		float dead = 0.0f; // Their dying back (the shader's dead tissue).
		float lodge = 0.0f; // Lying down: 0 upright, 1 flat on the ground.
		float old_share = 0.0f; // Last year's dead fronds still lying there, as a share of the fronds.
		float old_lodge = 1.0f;
	};
	void _join_wind(); // Every part takes the wind weight of the stem it hangs on, where it hangs (wind_joint).
	void _drought_cure(); // Summer drought: the open-ground herbs cure (vertex alpha) by the season's soil water.
	// Instanced parts (docs/ideas/instanced-parts-grass-bamboo.md): a plant's repeated leafy sub-parts grown once as
	// prototypes (leaves, plant space unscaled) and placed by transform, set by a builder (_build_bamboo) and assembled
	// by generate() into the mesh's meta plant_parts ([part mesh, MultiMesh of its records in the plant's space] pairs).
	struct PartProto {
		Builder leaves;
		LocalVector<Transform3D> xforms;
		LocalVector<Color> customs; // r: the wind weight of the stem where the record's twig hangs (wind_joint).
	};
	LocalVector<PartProto> part_protos;
	bool bamboo_parts = true;
	struct BambooTwig {
		Transform3D tb; // Its base frame (z along it).
		Vector3 side, branch_y;
		float tl = 0.0f, u = 0.0f;
		float wind = 0.0f; // The culm's wind weight at the node its branch leaves (wind_joint).
		float area = 0.0f; // Its grown leaves' area (plant space, unscaled).
	};
	void _bamboo_parts(const LocalVector<BambooTwig> &p_twigs);
	static float _builder_area(const Builder &p_b, int p_from_index = 0); // Its triangles' area from that index on.
	Ref<ArrayMesh> _assemble_mesh(TypedArray<Array> *r_arrays);
	Ref<ArrayMesh> _assemble_with_parts();
	void _mark_one_organ(const Ref<ArrayMesh> &p_mesh, const TypedArray<Array> &p_arrays);
	FrondSeason _frond_season(float p_emerge, float p_unroll, float p_onset, float p_span) const;
	// A flowering stem's stage. Without a season the builder's own draw decides (in seed or in flower).
	// r_dead: how far a stem in seed has died back (0 green, 1 a standing dead stalk).
	Bloom _bloom(bool p_mixed_seed = false, float *r_progress = nullptr, float *r_dead = nullptr);
	// Everything added while it lives (a flowering stem, its leaves and heads) takes the colours of a
	// dead stalk by p_dead, through the vertex colours.
	struct Wither {
		PlantGenerator *generator = nullptr;
		float dead = 0.0f;
		int from[SURFACE_MAX] = {};
		Wither(PlantGenerator *p_generator, float p_dead);
		~Wither();
	};
	HashMap<uint64_t, TextureSet> texture_cache;
	LeafTexture _leaf_texture_spec(bool p_petal) const;
	TextureSet _bake_leaf_texture(const LeafTexture &p_spec, uint32_t p_seed) const;
	enum PlantTexture {
		PLANT_TEXTURE_ALBEDO,
		PLANT_TEXTURE_NORMAL,
		PLANT_TEXTURE_BACKLIGHT,
	};
	static Ref<ImageTexture> _shared_plant_texture(const Ref<Image> &p_image, PlantTexture p_kind);
	TextureSet _bake_moss_texture(uint32_t p_seed) const;

protected:
	static void _bind_methods();

public:
	void set_preset(Preset p_preset) { preset = p_preset; }
	Preset get_preset() const { return preset; }
	void set_seed(int p_seed) { seed = p_seed; }
	void set_bank_face(float p_angle) { bank_face = p_angle; }
	float get_bank_face() const { return bank_face; }
	int get_seed() const { return seed; }
	void set_size(float p_size) { size = MAX(p_size, 0.01f); }
	float get_size() const { return size; }
	void set_leaf_color(const Color &p_color) { leaf_color = p_color; }
	Color get_leaf_color() const { return leaf_color; }
	void set_petal_color(const Color &p_color) { petal_color = p_color; }
	Color get_petal_color() const { return petal_color; }
	void set_centre_color(const Color &p_color) { centre_color = p_color; }
	Color get_centre_color() const { return centre_color; }
	void set_stem_color(const Color &p_color) { stem_color = p_color; }
	Color get_stem_color() const { return stem_color; }

	void set_lods(bool p_lods) { lods = p_lods; }
	void set_ray_proxies(bool p_enabled) { ray_proxies = p_enabled; }
	bool get_ray_proxies() const { return ray_proxies; }
	bool get_lods() const { return lods; }
	void set_bamboo_parts(bool p_on) { bamboo_parts = p_on; }
	bool get_bamboo_parts() const { return bamboo_parts; }
	void set_textures(bool p_textures) { textures = p_textures; }
	bool get_textures() const { return textures; }
	void set_texture_size(int p_size) { texture_size = CLAMP(p_size, 32, 2048); }
	void set_leaf_wear(float p_wear) { leaf_wear = CLAMP(p_wear, 0.0f, 1.0f); }
	void set_litter_leaves(const Array &p_leaves) { litter_leaves = p_leaves; }
	Array get_litter_leaves() const { return litter_leaves; }
	void set_litter_deposit(float p_deposit) { litter_deposit = CLAMP(p_deposit, 1.0f, 4.0f); }
	float get_litter_deposit() const { return litter_deposit; }
	void set_season(const Dictionary &p_season);
	Dictionary get_season() const { return season; }
	static Vector3 get_bloom_shares(Preset p_preset, const Dictionary &p_season);
	static float get_drought_cure(Preset p_preset, const Dictionary &p_season); // The dead share summer drought gives the preset (0 for those that keep green).
	// Wind pollination (docs/ideas/vegetation.md, "Ground mist and pollen"): how much pollen a brushed
	// plant of the preset sheds at full flower (0 for insect-pollinated plants), and the share of it
	// shedding on the season's day.
	static float get_pollen_amount(Preset p_preset);
	static float get_pollen_release(Preset p_preset, const Dictionary &p_season);
	// Sets the meta plant_preset, and pollen for wind-pollinated presets, on a species a make_* returns.
	static void tag_species(const Ref<Resource> &p_species, Preset p_preset);
	static float get_presence(Preset p_preset, const Dictionary &p_season);
	static float _mushroom_presence(Preset p_preset, const Dictionary &p_season);
	static bool is_silk(Preset p_preset) { return p_preset == PRESET_SHEET_WEB || p_preset == PRESET_ORB_WEB; }
	// Ground features, not herbs: a mower passes over or round them (mounds, dung, sod, wrack, webs, bales).
	static bool is_ground_feature(int p_preset) {
		return p_preset == PRESET_ANTHILL || p_preset == PRESET_WOOD_ANT_NEST || p_preset == PRESET_MOLEHILL || p_preset == PRESET_ROOTED_SOD || p_preset == PRESET_LEAF_BANK || p_preset == PRESET_FLOOD_WRACK || p_preset == PRESET_TURF_LIP || p_preset == PRESET_BANK_ROOTS || p_preset == PRESET_BANK_ROOTS_WOODY || p_preset == PRESET_COW_PAT || p_preset == PRESET_HORSE_DUNG || p_preset == PRESET_DEER_PELLETS || p_preset == PRESET_HAY_BALE || is_silk(Preset(p_preset));
	}
	// The drift size (PlantSpecies.drift_scale, m) a showy meadow flower forms by clonal spread and seed falling near
	// the parent, 0 for the rest (VegetationField3D.flower_drifts applies it to species that set none).
	static float get_flower_drift(int p_preset);
	// Whether the mesh is a generated plant (its first surface drawn with the plant shader).
	static bool is_plant_mesh(const Ref<Mesh> &p_mesh);
	static Ref<Shader> shared_parts_shader(const Ref<Shader> &p_loaded); // The live parts shader for a loaded one's code.
	// The live copy of a baked leaf or moss texture that came with a loaded set; null for any other texture.
	static Ref<Texture2D> shared_texture_for_loaded(const Ref<Texture2D> &p_loaded);
	static Ref<ArrayMesh> flatten_parts(const Ref<Mesh> &p_mesh); // Its instanced parts laid out as plain surfaces.
	// Each part's first records only, area kept; r_arrays (optional) gets each surface's arrays as built, so a caller can
	// read them without a read-back from the rendering server.
	static Ref<ArrayMesh> flatten_parts_sampled(const Ref<Mesh> &p_mesh, int p_max_records, TypedArray<Array> *r_arrays = nullptr);
	static bool is_mushroom(Preset p_preset) { return (p_preset >= PRESET_FLY_AGARIC && p_preset <= PRESET_HONEY_FUNGUS) || p_preset == PRESET_FAIRY_RING_MUSHROOM; }
	float get_leaf_wear() const { return leaf_wear; }
	int get_texture_size() const { return texture_size; }
	Ref<ArrayMesh> generate();
	TypedArray<ArrayMesh> generate_variants(int p_count);
	void apply_preset_colors();

	// Forest floor sets, matching TreeGenerator's stand types (docs/ideas/forest-floor.md).
	enum FloorStand {
		FLOOR_BEECH,
		FLOOR_OAK_MIXED,
		FLOOR_MONTANE_CONIFER,
		FLOOR_SUBALPINE,
		FLOOR_PINE_HEATH,
		FLOOR_RIPARIAN,
		FLOOR_HEDGEROW,
		FLOOR_NORTHERN_HARDWOOD,
		FLOOR_EASTERN_OAK,
		FLOOR_PINE_HEMLOCK,
		FLOOR_MEDITERRANEAN, // Cork and holm oak, stone pine (montado, dehesa): dry grass and herbs, rockrose and lavender patches.
		FLOOR_BOREAL_TAIGA, // Pine and spruce with birch burn patches: reindeer lichen under open pine, feather moss under spruce.
		FLOOR_MAX,
	};
	static Array stand_litter_leaves(FloorStand p_stand, const Dictionary &p_season = Dictionary());
	// Several species sets made at once on the worker threads (each call alone is serial): calls are
	// [method, args] of PlantGenerator's static make_* methods, or ["variants", preset, count]; the
	// results come back in the calls' order, the same as made one after another.
	static Array make_sets(const Array &p_calls);
	static void set_parallel_sets(bool p_enable) { parallel_sets = p_enable; }
	static bool is_parallel_sets() { return parallel_sets; }
	// How many of the last make_sets() call's sets came from the world cache (issue 431).
	static int get_last_sets_cached() { return last_sets_cached; }
	static bool parallel_sets;
	static void _make_set_job(void *p_jobs, uint32_t p_index);
	// A make_ method called on its own (not through make_sets) keeps its set in the world cache under the key make_sets
	// gives the same call (docs/ideas/scene-cache.md): _set_cached(name, args, ...) returns the set, made by p_make
	// (with p_user) only when the cache does not have it.
	static Variant _set_cached(const char *p_method, const Array &p_args, Variant (*p_make)(void *), void *p_user);
	static TypedArray<Resource> _make_bamboo(int p_variants, bool p_textures, const Dictionary &p_season, float p_impostor_range, float p_crown_base);
	static TypedArray<Resource> _make_bamboo_edge(const Ref<PlantSpecies> &p_grove, int p_variants, bool p_textures, const Dictionary &p_season);
	static void _make_set_job_run(void *p_job);
	static inline int last_sets_cached = 0;
	static TypedArray<Resource> make_floor(FloorStand p_stand, int p_variants = 3, bool p_textures = true, float p_impostor_range = 15.0f, const Dictionary &p_season = Dictionary());

	// Plants between stones (docs/ideas/vegetation.md, "Plants between stones").
	enum StoneStand {
		STONES_SCREE,
		STONES_RIVER,
		STONES_SHORE,
		STONES_MAX,
	};
	static TypedArray<Resource> make_stones(StoneStand p_stand, int p_variants = 3, bool p_textures = true, const Dictionary &p_season = Dictionary());

	// Waterside and wet-stone plants (docs/ideas/vegetation.md, "Waterside and wet-stone plants").
	enum BankStand {
		BANKS_STREAM, // Upland and lowland streams: tall herbs on the banks, aquatic moss on the stones.
		BANKS_LAKE, // Still water: marsh marigold and meadowsweet at the edge, no current.
		BANKS_FALLS, // Waterfall spray zones: liverworts and mosses on the wet rock.
		BANKS_MAX,
	};
	static TypedArray<Resource> make_banks(BankStand p_stand, int p_variants = 3, bool p_textures = true, const Dictionary &p_season = Dictionary());

	// Bog and moor plants (docs/ideas/vegetation.md, "Bog and moor plants").
	enum BogStand {
		BOG_BLANKET, // Upland blanket bog: hummocks with heather, cotton grass, asphodel in the lawns.
		BOG_VALLEY, // Valley mire: wetter, green sphagnum lawns and hollows, more cotton grass.
		BOG_MAX,
	};
	static TypedArray<Resource> make_bog(BogStand p_stand, int p_variants = 3, bool p_textures = true, const Dictionary &p_season = Dictionary());
	// Sand dunes by distance to the water: strandline embryo dunes, mobile marram foredunes, fixed
	// dunes behind (docs/ideas/vegetation.md, "Dune grass").
	enum DuneStand {
		DUNES_EMBRYO,
		DUNES_MOBILE,
		DUNES_FIXED,
		DUNES_SLACK,
		DUNES_MAX,
	};
	static TypedArray<Resource> make_dunes(DuneStand p_stand, int p_variants = 3, bool p_textures = true, const Dictionary &p_season = Dictionary());
	// Desert sand seas (docs/ideas/vegetation.md, "Arid ground"), placed by PlantSpecies.RULE_SAND_MOBILITY.
	enum DesertStand {
		DESERT_FLANKS, // Dune flanks and plinths: drinn tussocks.
		DESERT_INTERDUNE, // Interdune corridors: sparse drinn, the rain-flush annuals, soil crust.
		DESERT_OASIS, // Oases at desert springs (PlantSpecies.RULE_SPRING): the date palm stand and a ring of shrubs.
		DESERT_MAX,
	};
	// p_shrubs: TreeGenerator's desert shrubs too (calligonum, white broom, saltbush).
	static TypedArray<Resource> make_desert(DesertStand p_stand, int p_variants = 3, bool p_textures = true, const Dictionary &p_season = Dictionary(), bool p_shrubs = true);
	// Burnt ground (docs/ideas/vegetation.md, "Burnt ground and regrowth"), placed by PlantSpecies.RULE_BURN_AGE.
	enum BurnStand {
		BURN_HEATH, // Heather moor: charred stems, fire moss, fireweed, resprouting moor-grass.
		BURN_GRASS, // Grassland: resprouting tussocks, a little fire moss and fireweed.
		BURN_SCRUB, // Scrub: tall charred skeletons standing longer, fireweed between.
		BURN_MAX,
	};
	static TypedArray<Resource> make_burn(BurnStand p_stand, int p_variants = 3, bool p_textures = true, const Dictionary &p_season = Dictionary());
	// Beaver ponds and drained beaver meadows (docs/ideas/vegetation.md, "Beaver ponds and meadows").
	enum BeaverStand {
		BEAVER_POND, // An active pond: lilies, bulrush, tussock sedge, then rush, marsh marigold and meadowsweet up the shore.
		BEAVER_MEADOW, // The drained bed, by years since draining (WorldStand kind 4): rush and sedge, then a sedge and tall-grass meadow.
		BEAVER_MAX,
	};
	// The WorldStand disturbance kind a drained beaver pond is reported as (appended after beetle, 3).
	static constexpr int DISTURBANCE_BEAVER_KIND = 4;
	// Avalanche tracks: the ground layer where WorldStand marks DISTURBANCE_AVALANCHE (6), by years since the avalanche.
	static constexpr int DISTURBANCE_AVALANCHE_KIND = 6;
	static TypedArray<Resource> make_avalanche_track(int p_variants = 3, bool p_textures = true, const Dictionary &p_season = Dictionary());
	static TypedArray<Resource> make_beaver(BeaverStand p_stand, int p_variants = 3, bool p_textures = true, const Dictionary &p_season = Dictionary());
	// Boar rooting (docs/ideas/vegetation.md, "Boar rooting"), placed by PlantSpecies.RULE_ROOTING.
	enum RootingStand {
		ROOTING_WOOD, // Woodland floor: rooted sods, then herb Robert, nettle and dock.
		ROOTING_MEADOW, // Meadow and wood edge: rooted sods, then mayweed, dock, thistle and plantain.
		ROOTING_MAX,
	};
	static TypedArray<Resource> make_rooting(RootingStand p_stand, int p_variants = 3, bool p_textures = true, const Dictionary &p_season = Dictionary());
	// Anthills and molehills (docs/ideas/vegetation.md, "Anthills and molehills"). Their species carry the meta
	// "sward_mound" (the mound's radius at scale 1, m): GrassField3D keeps its blades out from under them.
	enum MoundSet {
		MOUNDS_MEADOW, // Old pasture: yellow meadow ant hills, molehills fresh, crusted and grassing over.
		MOUNDS_WOOD, // Woodland: wood ant nests at sunny conifer gaps and edges, a few molehills under broadleaves.
		MOUNDS_MAX,
	};
	// The meadow's flowering grasses (Yorkshire fog): culms and heads standing over the sward from May to August, gone
	// out of season; the far ground takes the heads' tint while they flower.
	static TypedArray<Resource> make_flowering_grasses(int p_variants = 3, bool p_textures = true, const Dictionary &p_season = Dictionary());
	static TypedArray<Resource> make_dry_tussocks(int p_variants = 3, bool p_textures = true, const Dictionary &p_season = Dictionary());
	static TypedArray<Resource> make_mounds(MoundSet p_set, int p_variants = 3, bool p_textures = true, const Dictionary &p_season = Dictionary());
	// Grazing roughs and dung (docs/ideas/vegetation.md, "Grazing roughs and dung").
	enum GrazeSet {
		GRAZE_CATTLE, // Cattle pasture: pats fresh to old, an ungrazed rough round each older one, docks and nettles on rich spots.
		GRAZE_HORSE, // Horse pasture: latrines (patches the horses dung in and never graze: roughs, piles, nettles and thistles).
		GRAZE_DEER, // Deer lawns (PlantSpecies.RULE_BROWSE): pellet groups where the browsing is heavy.
		GRAZE_MAX,
	};
	// Meadow fairy rings (docs/ideas/vegetation.md, "Meadow fairy rings"): the ring's mushrooms, placed on the rings
	// GrassField3D.fairy_rings shows (PlantSpecies.RULE_FAIRY_RING).
	static TypedArray<Resource> make_fairy_rings(int p_variants = 3, bool p_textures = true, const Dictionary &p_season = Dictionary());
	// Dewy webs (docs/ideas/vegetation.md): money spiders' sheet webs over the sward and orb webs on dry stems in the
	// open, drawn as silk by the shader and seen as the dew or hoarfrost beads them (WeatherMap3D's surface wetness
	// and frost); the season sets how many spiders there are.
	static TypedArray<Resource> make_dew_webs(int p_variants = 3, bool p_textures = true, const Dictionary &p_season = Dictionary());
	// Flood wrack lines (docs/ideas/vegetation.md, "Flood wrack lines"): the strand line a flood leaves along its
	// high-water mark (PlantSpecies.RULE_HIGH_WATER), laid along the contour (follow_flow: +X downhill).
	static TypedArray<Resource> make_flood_wrack(int p_variants = 3, bool p_textures = true, const Dictionary &p_season = Dictionary());
	// Turf overhangs (docs/ideas/vegetation.md, "Turf overhangs on cut banks"): the sod's lip over the top edge of a
	// cut bank or scarp (PlantSpecies.RULE_BANK_EDGE), overhanging the drop (the field turns mesh +X over it).
	static TypedArray<Resource> make_bank_turf(int p_variants = 3, bool p_textures = true, const Dictionary &p_season = Dictionary());
	static Ref<ArrayMesh> make_hay_bale(int p_seed = 0, bool p_textures = true);
	static TypedArray<Resource> make_bank_roots(int p_variants = 6, bool p_textures = true, const Dictionary &p_season = Dictionary());
	static TypedArray<Resource> make_grazing(GrazeSet p_set, int p_variants = 3, bool p_textures = true, const Dictionary &p_season = Dictionary());

	// Alpine and scree plants (docs/ideas/vegetation.md, "Alpine and scree plants").
	enum AlpineStand {
		ALPINE_FELLFIELD, // Exposed ridges blown free of snow: cushions and mats.
		ALPINE_GRASSLAND, // The closed sward of the slopes: curved sedge.
		ALPINE_SNOWBED, // Hollows where snow lies late: dwarf willow and moss.
		ALPINE_SCREE, // Moving scree: toadflax, saxifrage mats, avens.
		ALPINE_MAX,
	};
	static TypedArray<Resource> make_alpine(AlpineStand p_stand, int p_variants = 3, bool p_textures = true, const Dictionary &p_season = Dictionary());
	// A running bamboo grove (Phyllostachys, plant_bamboo.cpp): culms in clonal patches, crowns for the shade and LeafFall3D.
	static TypedArray<Resource> make_bamboo(int p_variants = 4, bool p_textures = true, const Dictionary &p_season = Dictionary(), float p_impostor_range = 45.0f, float p_crown_base = 0.0f);
	static TypedArray<Resource> make_bamboo_edge(const Ref<PlantSpecies> &p_grove, int p_variants = 3, bool p_textures = true, const Dictionary &p_season = Dictionary());
	// One loose leaf of a preset (its main leaf), for LeafFall3D: vertex-coloured, two-sided; variant 2, 5 ... old and
	// yellowed (an evergreen's oldest leaves are the ones the wind takes first). And its figures for the falling-plate
	// model, as TreeGenerator.get_leaf_physics: length, area, mass_fresh, mass_dry, flutter.
	static Ref<ArrayMesh> make_leaf_mesh(Preset p_preset, const Dictionary &p_season = Dictionary(), int p_variant = 0);
	static Dictionary get_leaf_physics(Preset p_preset);
	// Salt marsh by height in the tidal frame, and the shingle backshore above it (plant_saltmarsh.cpp).
	enum SaltmarshStand {
		SALTMARSH_PIONEER, // Bare mud about mean high water neaps: glasswort and cord-grass.
		SALTMARSH_MID, // Low to mid marsh: sea purslane, sea aster, sea lavender.
		SALTMARSH_HIGH, // High marsh: thrift, sea lavender, sea rush, a fine sward.
		SALTMARSH_SHINGLE, // The backshore above the tides: sea kale, sea campion, horned-poppy.
		SALTMARSH_MAX,
	};
	static TypedArray<Resource> make_saltmarsh(SaltmarshStand p_stand, int p_variants = 3, bool p_textures = true, const Dictionary &p_season = Dictionary());
	// The plants along a crop field's edge, placed by the distance to it (plant_margin.cpp).
	enum MarginStand {
		MARGIN_HEADLAND, // The crop's outer metres and the uncropped strip: corn poppy, cornflower, mayweed.
		MARGIN_VERGE, // The grass strip by the hedge: cow parsley, cocksfoot, nettle, knapweed.
		MARGIN_POPPY_FIELD, // An unsprayed cereal or first-year fallow red with poppies right across, cornflower and mayweed among them.
		MARGIN_MAX,
	};
	static TypedArray<Resource> make_margin(MarginStand p_stand, int p_variants = 3, bool p_textures = true, const Dictionary &p_season = Dictionary());
	// Atlantic heath on acid, oceanic, open ground (plant_heath.cpp).
	enum HeathStand {
		HEATH_DRY, // Free-draining ground: heather, bell heather, crowberry, wiry grasses.
		HEATH_WET, // Where water gathers, short of bog: cross-leaved heath, heather, cottongrass, sphagnum.
		HEATH_MARITIME, // Exposed cliff tops: wind-pruned heather and bell heather, thrift, crowberry.
		HEATH_MAX,
	};
	// p_shrubs: TreeGenerator's woody shrubs too (gorse, broom; heavy meshes, two variants each).
	static TypedArray<Resource> make_heath(HeathStand p_stand, int p_variants = 3, bool p_textures = true, const Dictionary &p_season = Dictionary(), bool p_shrubs = true);
	// Mediterranean scrub on summer-dry, mild ground (plant_scrub.cpp).
	enum ScrubStand {
		SCRUB_GARRIGUE, // Thin soil and rock: open rosemary, thyme and rockrose with bare ground between.
		SCRUB_MAQUIS, // Deeper soil: closed rockrose and lavender under the tall shrubs.
		SCRUB_MAX,
	};
	// p_shrubs: TreeGenerator's woody shrubs too (gum rockrose, kermes oak, lentisk).
	static TypedArray<Resource> make_scrub(ScrubStand p_stand, int p_variants = 3, bool p_textures = true, const Dictionary &p_season = Dictionary(), bool p_shrubs = true);
	// A TreeGenerator shrub (TreeGenerator::Preset, ShrubForm) for a heath or scrub set: its own meshes,
	// footprint, crown and far colour, at most two variants, in clumps; rules are the caller's.
	static Ref<PlantSpecies> make_woody_shrub(int p_tree_preset, int p_form, int p_variants, const Dictionary &p_season, float p_density, float p_patch_scale, float p_patch_cover, int p_seed);
	// The scrub's climate and soil rules on any species (TreeGenerator's woody scrub shrubs).
	static void apply_scrub_rules(const Ref<PlantSpecies> &p_species, ScrubStand p_stand);
	// Passes a year on a worn path that halve the preset's cover, by its growth form (0: not trampled).
	static float get_trample_resistance(Preset p_preset);
	// Years to full cover after a fire (PlantSpecies.burn_recovery); 0 for water plants and the burn presets.
	static float get_burn_recovery(Preset p_preset);
};

VARIANT_ENUM_CAST(PlantGenerator::Preset);
VARIANT_ENUM_CAST(PlantGenerator::Climber);
VARIANT_ENUM_CAST(PlantGenerator::FloorStand);
VARIANT_ENUM_CAST(PlantGenerator::StoneStand);
VARIANT_ENUM_CAST(PlantGenerator::BankStand);
VARIANT_ENUM_CAST(PlantGenerator::BogStand);
VARIANT_ENUM_CAST(PlantGenerator::DuneStand);
VARIANT_ENUM_CAST(PlantGenerator::DesertStand);
VARIANT_ENUM_CAST(PlantGenerator::BurnStand);
VARIANT_ENUM_CAST(PlantGenerator::BeaverStand);
VARIANT_ENUM_CAST(PlantGenerator::RootingStand);
VARIANT_ENUM_CAST(PlantGenerator::MoundSet);
VARIANT_ENUM_CAST(PlantGenerator::GrazeSet);
VARIANT_ENUM_CAST(PlantGenerator::AlpineStand);
VARIANT_ENUM_CAST(PlantGenerator::SaltmarshStand);
VARIANT_ENUM_CAST(PlantGenerator::MarginStand);
VARIANT_ENUM_CAST(PlantGenerator::HeathStand);
VARIANT_ENUM_CAST(PlantGenerator::ScrubStand);
