/**************************************************************************/
/*  tree_generator.h                                                      */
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

#include "plant_species.h"

#include "core/io/resource.h"
#include "core/math/random_pcg.h"
#include "core/object/worker_thread_pool.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"
#include "core/templates/span.h"
#include "scene/resources/material.h"
#include "scene/resources/mesh.h"

struct TreeLod; // A level of a tree's ladder (tree_generator.cpp).

// Trees and woody shrubs grown by a self-organizing growth model (docs/ideas/trees.md):
// Palubicki et al., "Self-organizing Tree Models for Image Synthesis", SIGGRAPH 2009 (buds
// compete for light in a shadow-propagation grid; vigor flows from the leaves to the base and
// back up by the Borchert-Honda model; branches that stay in shade are shed), with the
// developmental parameters of Stava et al., "Inverse Procedural Modelling of Trees", CGF 2014
// (branching and roll angles, phototropism, gravitropism, apical control by age, bud death,
// gravity bending). Branch radii follow the pipe model (Shinozaki et al. 1964).
class TreeGenerator : public Resource {
	GDCLASS(TreeGenerator, Resource);

public:
	enum Preset {
		PRESET_OAK,
		PRESET_BEECH,
		PRESET_BIRCH,
		PRESET_SCOTS_PINE,
		PRESET_NORWAY_SPRUCE,
		PRESET_HAZEL,
		PRESET_HAWTHORN,
		PRESET_LIME,
		PRESET_SYCAMORE_MAPLE,
		PRESET_ASH,
		PRESET_HORSE_CHESTNUT,
		PRESET_BLACK_ALDER,
		PRESET_WHITE_WILLOW,
		PRESET_LARCH,
		PRESET_SILVER_FIR,
		PRESET_ROWAN,
		PRESET_ELDER,
		PRESET_HOLLY,
		PRESET_YEW,
		PRESET_BOX,
		// Eastern North America.
		PRESET_SUGAR_MAPLE,
		PRESET_RED_MAPLE,
		PRESET_RED_OAK,
		PRESET_WHITE_OAK,
		PRESET_WHITE_PINE,
		PRESET_HEMLOCK,
		PRESET_AMERICAN_BEECH,
		PRESET_PAPER_BIRCH,
		PRESET_YELLOW_BIRCH,
		PRESET_WITCH_HAZEL,
		PRESET_MOUNTAIN_LAUREL,
		PRESET_GORSE,
		PRESET_BROOM,
		PRESET_GUM_ROCKROSE, // Cistus ladanifer (Mediterranean scrub, trees.md 5v).
		PRESET_KERMES_OAK, // Quercus coccifera.
		PRESET_LENTISK, // Pistacia lentiscus.
		PRESET_DWARF_FAN_PALM, // Chamaerops humilis (trees.md 5w).
		PRESET_STONE_PINE, // Pinus pinea (trees.md 5y).
		PRESET_CORK_OAK, // Quercus suber (trees.md 5aa).
		PRESET_HOLM_OAK, // Quercus ilex (trees.md 5ab).
		PRESET_WILD_OLIVE, // Olea europaea var. sylvestris (trees.md 5ac).
		PRESET_MARITIME_PINE, // Pinus pinaster (trees.md 5ac).
		PRESET_CAROB, // Ceratonia siliqua (trees.md 5ac).
		PRESET_BLACKTHORN, // Prunus spinosa (trees.md 5ad).
		PRESET_FIELD_MAPLE, // Acer campestre (trees.md 5ad).
		PRESET_DOG_ROSE, // Rosa canina (trees.md 5ad).
		PRESET_CALLIGONUM, // Calligonum comosum (trees.md 5ae).
		PRESET_WHITE_BROOM, // Retama raetam (trees.md 5ae).
		PRESET_SALTBUSH, // Atriplex halimus (trees.md 5ae).
		PRESET_DATE_PALM, // Phoenix dactylifera (trees.md 5ai).
		PRESET_ASPEN, // Populus tremula (trees.md 5bf): slender pioneer of root-sucker clones, trembling leaves.
		PRESET_BLACK_POPLAR, // Populus nigra (trees.md 5bf): massive floodplain tree, burred and leaning.
		PRESET_WILD_CHERRY, // Prunus avium (trees.md 5bf): tiered crown, banded red-brown bark, white in April.
		PRESET_HORNBEAM, // Carpinus betulus (trees.md 5bf): fluted grey stem, dense crown, shade tolerant.
		PRESET_SWEET_CHESTNUT, // Castanea sativa (trees.md 5bf): broad, long toothed leaves, spiral-furrowed bark.
		PRESET_GREEN_ALDER, // Alnus alnobetula (trees.md 5bh): many-stemmed shrub of avalanche tracks, stems swept downslope.
		// The shrub mantle of a moso bamboo grove's lit edge (trees.md 5bo; Fu et al. 2026, Mao et al. 2025).
		PRESET_CAMELLIA, // Camellia japonica: evergreen, leathery dark leaves, rose flowers in late winter.
		PRESET_LOROPETALUM, // Loropetalum chinense: much-branched, small hairy leaves, white strap petals in spring.
		PRESET_AZALEA, // Rhododendron simsii: many fine bristly branches, small leaves, red funnel flowers in spring.
		PRESET_TEA, // Camellia sinensis: evergreen, long serrate leaves, white flowers in autumn and winter.
		PRESET_KONARA_OAK, // Quercus serrata (trees.md 5bp): satoyama coppice oak, glandular-serrate obovate leaves.
		PRESET_SAWTOOTH_OAK, // Quercus acutissima (trees.md 5bp): satoyama coppice oak, narrow leaves with bristle teeth.
		PRESET_MAX,
	};

	enum Phyllotaxis {
		PHYLLOTAXIS_ALTERNATE, // One lateral bud per node, rotated by the divergence angle.
		PHYLLOTAXIS_OPPOSITE, // Two opposite buds per node, pairs crossed (decussate).
		PHYLLOTAXIS_WHORLED, // A whorl of buds at the end of each year's shoot only (pines, spruces).
	};

	// Stand types: which species grow together, after the European forest vegetation classes
	// (Ellenberg, "Vegetation Ecology of Central Europe", 1988; EUNIS G1-G3 and FA hedgerows).
	enum Stand {
		STAND_BEECH, // Fagion: beech, with sycamore and ash; sparse shrubs in gaps.
		STAND_OAK_MIXED, // Carpinion-type: oak and lime, ash in moist hollows, hazel coppice layer.
		STAND_MONTANE_CONIFER, // Spruce-fir(-beech) of the montane belt.
		STAND_SUBALPINE, // Larch and spruce up to the tree line, rowan.
		STAND_PINE_HEATH, // Scots pine on dry, poor ground, with birch and rowan.
		STAND_RIPARIAN, // Alder carr and willows along water, elder.
		STAND_HEDGEROW, // Hawthorn, hazel, elder, rowan, with open-grown oak, lime and chestnut standards.
		// Eastern North America.
		STAND_NORTHERN_HARDWOOD, // Sugar maple, American beech, yellow birch, hemlock in cool ravines.
		STAND_EASTERN_OAK, // Red and white oak with red maple; mountain laurel and witch-hazel beneath.
		STAND_PINE_HEMLOCK, // White pine and hemlock, paper birch in openings.
		STAND_COPPICE_STANDARDS, // Hazel coppice in coupes of different ages under oak and ash standards.
		STAND_WOOD_PASTURE, // Grazed: lapsed beech and oak pollards, open-grown oaks, thorn and holly.
		STAND_POLLARD_ROW, // Willow pollards along water, placed by the scene along its lines.
		STAND_STONE_PINE, // Stone pine parkland on coastal sands: open-grown umbrellas a crown apart.
		STAND_OLIVE_GROVE, // Old olive grove: open-centre olives on split, twisted trunks, about 10 m apart.
		STAND_DATE_OASIS, // Date palm oasis: tended palms in irrigated rows, wild clumps by the water, fruit trees beneath (trees.md 5ai).
		STAND_BEETLE_SPRUCE, // Spruce after a bark beetle outbreak: grey snag spots with a red front, living spruce between (trees.md 5aj).
		STAND_WINDTHROW, // Spruce after a winter storm: gaps of thrown and snapped trees lying down the storm's track, pioneers coming up (trees.md 5am).
		STAND_OLD_GROWTH_BEECH, // Primeval beech: a closed, three-layered canopy with veteran giants, gaps of one fallen giant each, every age under them, deadwood at all decay stages (trees.md 5an).
		STAND_BOREAL_TAIGA, // Taiga: narrow spruce and fire-scarred pine in a mosaic, birch in old burns, silver kelo (trees.md 5ap).
		STAND_ALDER_CARR, // Swamp: stilt-rooted black alder on tussocks over a flooded peat floor, birch on the hummocks (trees.md 5at).
		STAND_FLOODPLAIN_WILLOW, // Softwood floodplain: old split white willows standing in the floods, willow thickets on the bars (trees.md 5at).
		STAND_BEAVER_POND, // A beaver pond: drowned snags in the water, gnawed stumps, felled and half-gnawed willow and birch on the shore (trees.md 5au).
		STAND_DEER_WOOD, // A wood under heavy deer browsing: a browse line under the low crowns, saplings hedged into bushes, poles stripped, no shrub layer (trees.md 5aw).
		STAND_ICE_STORM, // Northern hardwoods after an ice storm: broken tops and stripped limbs, paper birch bent to the ground, ice-broken wood below (trees.md 5be).
		STAND_MAX,
	};
	// The disturbance whose legacy a make_succession() species is (meta "succession_kind"; -1 any). Fire's legacies are
	// the fire bands (RULE_BURN_AGE).
	// Same numbers as vegetation's RULE_DISTURBANCE and WorldStand.disturbance_at (append only).
	enum SuccessionKind {
		SUCCESSION_NONE = 0,
		SUCCESSION_FIRE = 1,
		SUCCESSION_WIND = 2,
		SUCCESSION_BEETLE = 3,
		SUCCESSION_BEAVER = 4, // A beaver pond drained (the dam failed): the beaver meadow (trees.md 5bb).
		SUCCESSION_AVALANCHE = 6, // A dense avalanche broke the stand (WorldStand DISTURBANCE_AVALANCHE; trees.md 5bh).
	};
	enum BeaverCut {
		BEAVER_NONE = 0,
		BEAVER_GNAWED = 1,
		BEAVER_STUMP = 2,
		BEAVER_FELLED = 3,
	};

	// Leaf architecture (Ellis et al., Manual of Leaf Architecture, 2009).
	enum LeafKind {
		LEAF_SIMPLE,
		LEAF_LOBED, // Pinnately lobed: oaks, hawthorn.
		LEAF_PALMATE, // Palmately lobed: sycamore, maples.
		LEAF_PINNATE, // Pinnately compound: ash, rowan, elder.
		LEAF_DIGITATE, // Palmately compound: horse chestnut.
		LEAF_NEEDLE,
	};

	enum Climber {
		CLIMBER_NONE,
		CLIMBER_IVY, // Hedera helix: root-climbing up the stem, evergreen.
		CLIMBER_LIANA, // Clematis vitalba, wild grape: hanging from the limbs, looping between them.
		CLIMBER_HONEYSUCKLE, // Lonicera: twining in spirals round thin stems and limbs.
		CLIMBER_MAX,
	};

	enum Region {
		REGION_EUROPE,
		REGION_NORTH_AMERICA,
		REGION_MAX,
	};

	enum Param {
		PARAM_YEARS, // Growth iterations (years).
		PARAM_INTERNODE_LENGTH, // Metres, in the first year; also the shadow grid cell.
		PARAM_INTERNODE_LENGTH_AGE, // Per-year factor on the internode length (shoots shorten with age).
		PARAM_MAX_SHOOT, // Most internodes one bud makes in a year.
		PARAM_VIGOR, // Borchert-Honda alpha: vigor at the base per unit of collected light.
		PARAM_APICAL_DOMINANCE, // Borchert-Honda lambda while young (0.5 = no preference).
		PARAM_APICAL_DOMINANCE_OLD, // Lambda once mature: decurrent crowns lose apical control.
		PARAM_MATURITY, // Years over which lambda moves from young to old.
		PARAM_BRANCH_ANGLE, // Degrees between a lateral bud and its parent.
		PARAM_BRANCH_ANGLE_VARIANCE, // Degrees.
		PARAM_DIVERGENCE, // Phyllotaxis roll between successive nodes, degrees.
		PARAM_WHORL_BUDS, // Buds per whorl (whorled phyllotaxis).
		PARAM_DIRECTION_NOISE, // Degrees of random turn per internode.
		PARAM_PHOTOTROPISM, // Weight of the best-lit direction.
		PARAM_GRAVITROPISM, // Upward pull on laterals (negative: drooping).
		PARAM_TRUNK_GRAVITROPISM, // Upward pull on the leader(s).
		PARAM_SHADOW_STRENGTH, // Shadow a leafy bud casts on its own cell (Palubicki a).
		PARAM_SHADOW_FALLOFF, // Per-level falloff of the shadow pyramid (Palubicki b > 1).
		PARAM_SHADOW_DEPTH, // Levels of the shadow pyramid.
		PARAM_BUD_LIGHT_MIN, // Buds below this light die.
		PARAM_BUD_IDLE_YEARS, // Years a bud may stay dormant before it dies.
		PARAM_SHED_RATIO, // A branch whose light per internode falls below this is shed.
		PARAM_DEAD_BRANCH_KEEP, // Share of shed branches that stay on as dead wood.
		PARAM_TIP_RADIUS, // Metres.
		PARAM_PIPE_EXPONENT, // Pipe model exponent (2 = da Vinci's rule).
		PARAM_GRAVITY_BENDING, // Sag of branches under their own weight.
		PARAM_STEMS, // Stems from the base (1 for trees; shrubs have several).
		PARAM_STEM_SPREAD, // Degrees from vertical of the outer stems.
		PARAM_BASAL_SPROUTS, // Chance per year of a new stem from the base (basitony).
		PARAM_ROOT_FLARE, // Extra trunk radius at the ground, as a fraction.
		PARAM_LEAF_SIZE, // Leaf or needle length, metres.
		PARAM_LEAVES_PER_INTERNODE,
		PARAM_LEAF_YEARS, // Years a shoot keeps its leaves (1 deciduous, several for needles).
		PARAM_NEEDLES, // 1: needles instead of broad leaves.
		PARAM_TWIG_DROOP, // Downward hang of thin shoots (birch, spruce), radians at the tip.
		PARAM_LEAF_WIDTH, // Leaf blade width over length (willow narrow, chestnut leaflets broad).
		PARAM_APICAL_CONTROL, // Shoot growth on a branch of order k is scaled by this^k (Stava 2014; excurrent conifers < 1).
		PARAM_LATERAL_EXTENSION, // Shoot length on a branch of order k is scaled by this^k; length only, not vigor.
		PARAM_CROWN_CONE, // Excurrent crown: branches reach at most this times their depth below the top (0: off).
		PARAM_LEADER_GROWTH, // Most metres a leader grows in a year (0: no limit).
		PARAM_MAX,
	};

private:
	struct Node {
		Vector3 start;
		Vector3 dir;
		float length = 0.0f;
		int parent = -1;
		int main = -1; // Child that continues this axis.
		int first_lateral = -1;
		int next_sibling = -1; // Next lateral of the same parent.
		int order = 0; // 0: trunk or a basal stem; laterals add one.
		int born = 0; // Year the internode grew.
		float radius = 0.0f;
		float light_main = 0.0f; // Light collected through the main continuation (and terminal bud).
		float light_lateral = 0.0f; // Light collected through laterals (and lateral buds).
		float vigor = 0.0f;
		int count = 1; // Internodes in this subtree.
		bool dead = false; // Shed but kept as dead wood: no buds, no leaves, frozen radius.
		bool removed = false;
		bool leafy = false;
		bool spur = false; // Short shoots with leaves on older wood, shading the crown as it grows (_build_light_grid).
		bool pole = false; // A resprout's axis after a cut (section 5l): vigorous and straight.
		bool layered = false; // A krummholz stem from a limb rooted in the ground (section 5s): grows as a stem.
		int stem_level = 0; // Forks since the trunk on this stem (decurrent leader split, trees.md 5z).
		int stem_born = 0; // Year this stem forked off (0 for the trunk).
		Vector3 end() const { return start + dir * length; }
	};

	struct Bud {
		int node = -1; // Internode carrying the bud, at its end.
		Vector3 dir;
		bool terminal = false;
		bool alive = true;
		int idle = 0;
		float light = 0.0f;
		float vigor = 0.0f;
		bool sprout = false; // A cut stem's resprout (section 5l): keeps its node's order.
		bool layer = false; // A stem rising where a krummholz limb rooted (section 5s).
		bool fork = false; // One of the stems a leader splits into (trees.md 5z): keeps its node's order.
	};

	// The leader split of decurrent crowns (trees.md 5z): the leader stops at fork_height and a
	// few stems of equal rank take over; each of them forks again every fork_every years, up to
	// fork_levels times. fork_height 0: no split.
	struct ForkRule {
		float fork_height = 0.0f;
		int stems = 3;
		int fork_every = 8;
		int levels = 2;
		float angle = 35.0f; // Degrees off the parent stem.
		float gravitropism = 0.1f; // The forked stems' upward bend (the trunk's is far stronger).
		float side = 1.0f; // Vigor of the side shoots off a forked stem: under 1 they stay thin and the stems dominate.
		float lift = 0.0f; // Open-grown too, the stems are clear of limbs up to this share of the height (5y).
	};
	ForkRule _fork_rule() const;
	// A species' measured stem and crown (Pretzsch et al. 2015; trait: Purves et al. 2007).
	struct CrownFit {
		Preset preset;
		float a, alpha; // Height: ln h = a + alpha ln d, 5% quantile (Table 4). alpha 0: no measured bole.
		float ca, calpha; // Crown radius: ln cr = ca + calpha ln d, 95% quantile (Table 2).
		float trait; // Crown shape score T, 0 columnar to 1 broad (Purves et al. 2007, Table S3).
		float shade; // Share of open light on its lowest shade leaves.
		float w0 = 0.0f, w1 = 0.0f, w2 = 0.0f; // Crown width instead, where w1 > 0: w0 + w1 d^w2 (m).
		float top_a = 0.0f, top_alpha = 0.0f; // Tallest measured, where top_a != 0: ln h = top_a + top_alpha ln d, 95% quantile.
		float mid_a = 0.0f, mid_alpha = 0.0f; // Median height, the same.
	};
	const CrownFit *_crown_fit() const;
	float _stand_room() const;
	float _crown_diameter(float p_height, int p_year) const;
	float _crown_base_share(float p_height, int p_year) const;
	float _crown_reach(float p_depth, float p_height, int p_year) const;

	struct Builder {
		PackedVector3Array verts;
		PackedVector3Array normals;
		PackedVector2Array uvs;
		PackedColorArray colors;
		PackedInt32Array indices;
		// Bark only: tangents along u (around the stem), w = 1; vertices built without one get
		// a padded tangent in end().
		PackedFloat32Array tangents;
		bool use_tangents = false;
		// Parts for LODs: first index, index count, first vertex, vertex count; and a size (tube
		// radius for bark).
		LocalVector<Vector4i> parts;
		LocalVector<float> part_size;
		// Skin (rigged trees): four bone indices and weights per vertex; parts take `bone`.
		PackedInt32Array bones;
		PackedFloat32Array weights;
		int bone = 0;
		// Bark relief (section 2a): a displaced tube is drawn only at LOD 0 (and by the path
		// tracer), the plain tube it replaces only at the coarser levels.
		enum Role : uint8_t {
			ROLE_ALL,
			ROLE_RELIEF,
			ROLE_PLAIN,
			ROLE_SPRAYED, // A thin shoot inside its own needle sprays, whose image shows the twig too.
		};
		LocalVector<uint8_t> part_role;
		uint8_t role = ROLE_ALL;
		// Bark only: the lichen layer's UV2 from UV, per part (scale u, scale v, offset u, offset
		// v; zero scale: no lichen there), so its pattern does not repeat with the bark's tile.
		Vector4 uv2_map;
		LocalVector<Vector4> part_uv2;
		// Bark only: vertices that are not bark (a log's broken end face), left out of peeling.
		LocalVector<uint32_t> not_bark;
		// Bark only: per vertex, the relief's offset (metres, 0 on plate tops, negative in furrows)
		// and its scale, so lost bark can sink to the furrow floor; vertices without one read 0.
		LocalVector<Vector2> relief_off;
		// Bark only: per vertex, bare wood where a living stem was wounded (section 5p); vertices
		// without one read 0. _peel_bark takes the larger of it and dead wood's peeling.
		LocalVector<float> wound;
		// Bark only: per vertex, char on a fire scar's wood (0-1; trees.md 5ar), drawn by the bark material's wood
		// branch from UV2 (a negative v: lichen UV2 is never negative). Empty when nothing is charred.
		LocalVector<float> wood_char;
		// Bark only: vertices added after the parts were closed (a log's peel edge, section 5o),
		// each with the part whose UV2 map it takes.
		LocalVector<Vector2i> extra_part;
		void begin(Vector4i &r_part) const { r_part = Vector4i(indices.size(), 0, verts.size(), 0); }
		void end(Vector4i &r_part, float p_size) {
			r_part.y = indices.size() - r_part.x;
			r_part.w = verts.size() - r_part.z;
			// Padding grown in one resize each (it was twelve push_backs a vertex, each a copy-on-write check and a
			// resize): the same values in the same places.
			if (use_tangents && tangents.size() < verts.size() * 4) {
				const int old = tangents.size();
				const int groups = (verts.size() * 4 - old + 3) / 4;
				tangents.resize(old + groups * 4);
				float *t = tangents.ptrw() + old;
				for (int g = 0; g < groups; g++) {
					t[g * 4 + 0] = 1.0f;
					t[g * 4 + 1] = 0.0f;
					t[g * 4 + 2] = 0.0f;
					t[g * 4 + 3] = 1.0f;
				}
			}
			const int missing = verts.size() - bones.size() / 4;
			if (missing > 0) {
				const int ob = bones.size();
				const int ow = weights.size();
				bones.resize(ob + missing * 4);
				weights.resize(ow + missing * 4);
				int32_t *bp = bones.ptrw() + ob;
				float *wp = weights.ptrw() + ow;
				for (int v = 0; v < missing; v++) {
					bp[v * 4 + 0] = bone;
					bp[v * 4 + 1] = 0;
					bp[v * 4 + 2] = 0;
					bp[v * 4 + 3] = 0;
					wp[v * 4 + 0] = 1.0f;
					wp[v * 4 + 1] = 0.0f;
					wp[v * 4 + 2] = 0.0f;
					wp[v * 4 + 3] = 0.0f;
				}
			}
			if (r_part.y > 0) {
				parts.push_back(r_part);
				part_size.push_back(p_size);
				part_role.push_back(role);
				part_uv2.push_back(uv2_map);
			}
		}
	};
	// One bone of the wind rig (docs/ideas/trees.md, section 3a).
	struct RigBone {
		int parent = -1;
		Vector3 pivot;
		Vector3 dir;
		float length = 0.0f;
		float radius = 0.0f; // At the middle of the bone: sets its bending stiffness.
		float zeta = 0.15f;
		int axis = -1; // First node of the axis it belongs to (-1: root).
		int segment = 0; // Segment of a split stem.
		int group = 0; // First bone of its axis.
		double compliance = 0.0; // Radians per N m at its base.
		// Along the bone: the share of its bend reached by each node's end (offset from the pivot, share), from its
		// compliance profile; a branch off it inherits the share at its fork (RIG_ATTACH).
		LocalVector<Vector2> bend_profile;
		float attach = 1.0f;
		bool stem = false;
		// Accumulated over everything the bone carries: drag area (and its first moment), mass
		// (and its first and second moments).
		double a0 = 0.0, m0 = 0.0, m2 = 0.0;
		Vector3 a1, m1;
	};
	LocalVector<RigBone> rig;
	LocalVector<int> node_bone;
	// The dwarf fan palm (trees.md 5w): laid out by _grow_palm, not grown by shoots.
	struct PalmFrond {
		int node = -1; // The petiole's last node: the hastula, where the blade fans out.
		float blade = 0.3f; // Blade radius, metres.
		int segments = 18;
		bool dead = false;
		bool pinnate = false; // A feather leaf (date palm): the petiole runs on as the rachis, pinnae along it.
		int first = -1; // Pinnate: the frond's first node (the sheath at the crown).
	};
	LocalVector<PalmFrond> palm_fronds;
	LocalVector<int> palm_trunks; // Trunk nodes, for the leaf-base stubs.
	LocalVector<int> palm_crowns; // Each stem's top node.
	void _grow_palm();
	void _grow_date_palm();
	void _date_palm_frond(Builder &r_leaves, const PalmFrond &p_f);
	void _date_palm_trunk(Builder &r_bark, int p_trunk_first, int p_trunk_last);
	void _palm_geometry(Builder &r_bark, Builder &r_leaves);
	LocalVector<float> node_drag; // m2 of effective frontal area per node (wood and foliage).
	// Snow caps (trees.md 5al): one site per needle brush that lies level enough to hold snow.
	struct CapSite {
		int node = 0;
		Vector3 center; // Middle of the brush's top (tree space).
		Vector3 along; // Horizontal, out along the brush.
		float slope = 0.0f; // Rise per metre along `along`.
		float length = 0.0f;
		float half_width = 0.0f;
		uint32_t seed = 0;
	};
	LocalVector<CapSite> cap_sites;
	mutable Ref<StandardMaterial3D> cap_material;
	Array _snow_cap_meshes(const LocalVector<CapSite> &p_sites) const;
	LocalVector<CapSite> _merged_cap_sites() const;
	LocalVector<float> node_mass; // kg per node.
	LocalVector<float> axis_offset; // Per node: arc length from its axis start to the node's start.
	HashMap<int, Vector2> stem_segments; // Stem axis -> (segments, segment length).
	HashMap<int, int> axis_bone; // Boned axis -> its (first) bone.
	void _build_rig();
	void _apply_decay();
	void _fell();
	void _shed_branch();
	PackedFloat32Array _collider_data() const;
	void _skin_stem(Builder &r_b, const Vector4i &p_part, int p_axis, const LocalVector<Vector3> &p_points, int p_sides) const;
	bool _stem_wood(const RigBone &p_bone) const;
	PackedFloat32Array _rig_data() const;
	Dictionary _bark_lods(const Builder &p_bark) const;
	static void _small_levels(const Builder &p_b, int p_end, Dictionary &r_lods);
	Dictionary _shoot_levels(Builder &r_shoot, const LocalVector<Vector4> &p_leaves, const Span<TreeLod> &p_lods, bool p_gorse) const;
	static void _piece_levels(const Builder &p_parts, bool p_camera, Dictionary &r_lods);
	static void _leaf_shadow_levels(Builder &r_leaves, PackedInt32Array &r_outline, PackedInt32Array &r_diamond);
	Dictionary _leaf_lods(Builder &r_leaves, bool p_twins = true) const;
	static void _reduce_blades(const Builder &p_src, const Vector4i &p_part, int p_shape, bool p_own, Builder &r_out);
	static void _reduce_solids(const Builder &p_src, const Vector4i &p_part, Builder &r_out, const LocalVector<float> *p_widths = nullptr, LocalVector<Vector4i> *r_pieces = nullptr);
	static LocalVector<float> _solid_widths(const Builder &p_src, const Vector4i &p_part);
	static float _solid_levels(Builder &r_part, const LocalVector<float> &p_errors, bool p_far, Dictionary &r_lods);
	static float _blade_distance(const Builder &p_a, const Vector4i &p_pa, const Builder &p_b, const Vector4i &p_pb);
	float _brush_coverage(const Builder &p_leaves, const LocalVector<Vector4i> &p_parts, float p_grow) const;
	void _promote_lod1(Builder &r_b, Dictionary &r_lods) const;
	void _compact_vertices(Builder &r_b, Dictionary &r_lods, PackedVector2Array *r_uv2) const;
	// Climber leaves from PlantGenerator.make_climber_leaves (one baked set per climber, shared),
	// instanced into their own surface; empty when climber_plant_leaves is off.
	Builder climber_leaf_b;
	Builder climber_adult_b; // Ivy's adult leaves, on their own material (trees.md 5i).
	bool climber_plant_leaves = true;
	float leaf_flutter = 1.0f; // Leaf flutter amount (trees.md 3b); 0 keeps the plain material.
	float crown_occlusion = 1.0f; // Raster sky occlusion inside the crown, baked per leaf (trees.md 5bl); 0 off.
	// The crown's sky visibility on a grid of cells, as _crown_occlusion() finds it; empty: all of the sky.
	struct CrownSky {
		LocalVector<float> vis;
		Vector3 origin;
		float cell = 1.0f;
		int dx = 0, dy = 0, dz = 0;
		float at(const Vector3 &p_point) const;
	};
	PackedByteArray _crown_occlusion(const Builder &p_b, const LocalVector<Vector4> *p_extra = nullptr, const LocalVector<Vector3> *p_points = nullptr, LocalVector<float> *r_points = nullptr, CrownSky *r_sky = nullptr) const;
	CrownSky crown_sky; // The built crown's, for its far hull (_crown_hull()).
	// Instanced shoots (trees.md 9j): the twigs the crown loop asked for, placed after it from prototypes.
	struct ShootSite {
		Vector3 base;
		Vector3 dir;
		float len = 0.0f;
		float r = 0.0f;
		int leaves = 0;
		float keep = 1.0f; // The node's leaf keep: the shoot is kept with this chance (its leaves are not thinned).
		bool bare = false; // Gorse: the spines round a shoot the bark already draws, no twig of their own.
	};
	LocalVector<ShootSite> shoot_sites;
	bool shoots_on = false; // This build places its leafy twigs as shoots.
	bool flowers_instanced = false; // And gorse's flowers and pods as parts.
	bool gorse_far = false; // A gorse's far mesh (its near mesh split off): half of its parts' records.
	LocalVector<Vector4> shoot_occluders; // Leaf area of the placed shoots (centre, area) for the crown occlusion.
	Array flower_parts; // The same for gorse's flowers and pods (_grow_crown_parts()).
	Array shoot_parts; // [prototype mesh, MultiMesh] pairs of this build; the MultiMeshes become the mesh's parts.
	static constexpr int SHOOT_PITCHES = 3;
	static constexpr int SHOOT_COUNTS = 3; // Leaf count classes: two or fewer, three to five, six and more.
	static constexpr int SHOOT_LENGTHS = 2;
	static constexpr int SHOOT_MIN_NODES = 1000; // Leafy shoots below which a tree grows its own (saplings).
	Ref<Material> _flutter_material(const Ref<StandardMaterial3D> &p_base, float p_leaf_size) const;
	bool _leaves_are_thin_casters(const Ref<StandardMaterial3D> &p_base) const;
	Vector3 _leaf_mean_light(const Ref<StandardMaterial3D> &p_base) const;
	Ref<Material> _lichen_material(const Ref<StandardMaterial3D> &p_base, bool p_parts = false);
	Ref<Texture2D> lichen_texture;
	Ref<Texture2D> _lichen_texture();
	// Bracket fungi (trees.md 5g): fruiting bodies of wood-decay fungi on veteran trees, snags and
	// logs, by host and decay class, in their own surface.
	void _grow_fungi(const Builder &p_bark, Builder &r_fungi);
	// Small woody and evergreen parts in the crown (section 5n): cones, catkins, seed keys,
	// mistletoe, witches' brooms. Returns the index count of the large parts (mistletoe, brooms),
	// which the coarser LODs keep. r_units: a mistletoe ball's pieces (stems, leaves, berries, the swelling), each an
	// index range, so the coarser levels thin a ball as the tree's own bark and leaves thin (trees.md 9d).
	struct CrownUnit {
		int i0 = 0, in = 0; // Index range.
		int v0 = 0, vn = 0; // Vertex range (a leaf's, grown about its first vertex).
		float r = 0.0f; // A stem's or swelling's radius.
		uint8_t kind = 0; // 0 stem or swelling, 1 leaf, 2 berry.
	};
	int _grow_crown_parts(Builder &r_b, LocalVector<CrownUnit> *r_units = nullptr);
	Ref<Texture2D> fungus_texture;
	Ref<Texture2D> wood_texture;
	Ref<Texture2D> wood_normal_texture;
	Ref<Texture2D> _wood_texture(bool p_normal);
	Builder wood_b; // Broken wood: fracture faces, splinters, torn bark (surface "wood").
	void _fracture(const Vector3 &p_end, const Vector3 &p_dir, float p_r, float p_old, uint32_t p_seed, const Vector3 &p_tension = Vector3());
	void _gnaw_face(const Vector3 &p_end, const Vector3 &p_dir, float p_r, float p_old, uint32_t p_seed);
	void _beaver_stump(int p_year);
	void _beaver_strip();
	float _beaver_waist_at(const Vector3 &p_pos, float *r_axis_r = nullptr) const;
	void _beaver_waist(Builder &r_b, bool p_bark);
	PackedFloat32Array fungi_points; // Mesh meta tree_fungi: 8 floats per cluster.
	int64_t fungi_index_end = 0; // Fungi surface indices before the lichen strands (LOD 1 keeps these).
	Ref<Texture2D> _fungus_texture();
	float _lichen_amount() const;
	float _lichen_at(const Vector3 &p_pos, float p_radius, float p_moss) const;
	// Bark lost from dead wood (trees.md 5f): 0 bark, 1 bare, 0.5 the edge.
	float _bare_amount() const;
	float _bare_at(const Vector3 &p_pos, const Vector3 &p_normal, const Vector3 &p_axis, float p_ground) const;
	void _peel_bark(Builder &r_bark);
	void _split_peel_edge(Builder &r_b, const LocalVector<Vector3> &p_orig, const LocalVector<float> &p_bare, const LocalVector<float> &p_depth, const LocalVector<uint8_t> &p_skip);
	// Bark stories (section 5p): wounds on the main stem, planned per tree before the mesh.
	enum WoundKind : uint8_t {
		WOUND_LIGHTNING,
		WOUND_FROST,
		WOUND_DEER,
		WOUND_SQUIRREL,
		WOUND_CHECK, // A drying check down a log (section 5o).
		WOUND_CHEVRON, // A shed branch's scar and its two arms below it (section 5r); geometry only.
		WOUND_IMPACT, // An avalanche's impact scar on the upslope face (trees.md 5bh): s0 centre, s1 half height.
	};
	struct Wound {
		WoundKind kind = WOUND_LIGHTNING;
		float s0 = 0.0f, s1 = 0.0f; // Along the stem, metres from its foot (squirrel: centre, half height).
		float az0 = 0.0f; // Round the stem (radians) at s0.
		float twist = 0.0f; // Radians per metre up the stem (the grain's spiral).
		float half_w = 0.0f; // Half width across the stem, metres.
		float age = 0.0f; // Years since the wound.
		float extra = 0.0f; // Chevron: the arms' length (metres); negative when no scar is drawn (a stub stands there).
		uint32_t salt = 0;
	};
	LocalVector<Wound> wounds;
	// The main stem's surface after wounding, for the resin (max radius per 2 cm along and 96
	// steps round), and its centreline.
	LocalVector<float> wound_surf;
	LocalVector<Vector3> wound_pts;
	LocalVector<float> wound_rad;
	LocalVector<float> wound_arc;
	// Per wound_surf bin, the bark vertex that set its radius and that vertex's part (x -1: none).
	LocalVector<Vector2i> wound_vtx;
	float _krumm_cap(const Vector3 &p_q, float *r_slope) const;
	void _plan_wounds();
	void _plan_chevrons();
	void _grow_chevrons(Builder &r_bark);
	bool _wounds_resin() const;
	// Offset out from the stem (metres), bare wood 0..1 and darkening 0..1 at s along the main
	// stem and az round it, on a stem of radius p_r; p_only: one wound (-1 all).
	Vector3 _wound_at(float p_s, float p_az, float p_r, int p_only = -1) const;
	void _grow_checks();
	void _grow_resin(Builder &r_resin);
	// Where a lying stem's features are, for plants that root at them (vegetation's honey
	// fungus): peel edges and checks, 8 floats each (mesh meta "tree_deadwood_features").
	PackedFloat32Array deadwood_features;
	// Slots: the Climber kinds, then CLIMBER_MAX for ivy's adult leaves (trees.md 5i).
	static Array _plant_climber_leaves(int p_slot);
	static Array plant_climber_cache[CLIMBER_MAX + 1];
	// The same leaves' arrays, read once: reading a mesh back from the RenderingServer waits on
	// the render thread for every leaf, and blocks near meshes built on worker threads.
	struct ClimberLeafShape {
		PackedVector3Array verts;
		PackedVector3Array normals;
		PackedVector2Array uvs;
		PackedInt32Array indices;
	};
	static LocalVector<ClimberLeafShape> plant_climber_shapes[CLIMBER_MAX + 1];
	// Per preset: the scan's detail (r: luminance over its local mean, x0.5; gb: normal slope over the local mean
	// slope, +0.5), the metres one tile covers, and how strongly it applies (0: no scan).
	static Ref<Texture2D> bark_scan_detail[PRESET_MAX];
	static Vector2 bark_scan_tile[PRESET_MAX];
	static float bark_scan_strength[PRESET_MAX];
	static Ref<Texture2D> wood_scan_detail;
	static Vector2 wood_scan_tile;
	static float wood_scan_strength;
	// Per preset: scanned leaves unwrapped into the blade's UV frame (docs/bench/trees/leaf_atlas.py), one leaf a
	// column, multiplied over the procedural venation (_leaf_albedo); and the number of columns.
	static Ref<Image> leaf_scan_image[PRESET_MAX];
	static Ref<Texture2D> leaf_scan_composite[PRESET_MAX]; // The scan times the venation (_leaf_albedo).
	static int leaf_scan_cols[PRESET_MAX];
	static float leaf_scan_strength[PRESET_MAX];
	static float leaf_scan_aspect[PRESET_MAX]; // Leaf cards: half-width over length (0: an unwrapped atlas, no cut).
	static float leaf_scan_fill[PRESET_MAX]; // Leaf cards: the share of the card the leaf covers.

public:
	// Scanned bark and wood detail (docs/ideas/scan-textures.md): reads scans.cfg in p_dir (art repository
	// trees/scans), one section per bark scan naming the presets it serves, and [wood] for the wood under lost bark;
	// returns the presets given a bark scan, plus one for the wood; sections with leaf_atlas (and cols) give the presets
	// scanned leaves and count one per preset. Call before generating.
	static int load_scan_set(const String &p_dir, int p_max_size = 2048);
	static void free_climber_leaves() {
		for (Ref<Texture2D> &t : bark_scan_detail) {
			t.unref();
		}
		wood_scan_detail.unref();
		for (Ref<Image> &t : leaf_scan_image) {
			t.unref();
		}
		for (Ref<Texture2D> &t : leaf_scan_composite) {
			t.unref();
		}
		for (Array &a : plant_climber_cache) {
			a.clear();
		}
		for (LocalVector<ClimberLeafShape> &a : plant_climber_shapes) {
			a.clear();
		}
		for (BarkSet &b : shared_bark_sets) {
			b = BarkSet();
		}
		for (Ref<Texture2D> &t : loaded_bark_textures) {
			t.unref();
		}
		MutexLock lock(shared_shader_mutex);
		shared_shaders.clear();
	}

private:
	Preset preset = PRESET_OAK;
	int seed = 0;
	float params[PARAM_MAX] = {};
	Phyllotaxis phyllotaxis = PHYLLOTAXIS_ALTERNATE;
	float forest_shade = 0.0f;
	// A forest edge tree (trees.md 5as): 0 inside the stand, 1 at the edge with the open on its +X side, where the
	// neighbours' shade is gone and side light keeps the low branches.
	float edge_open = 0.0f;
	float forest_spacing = 4.0f;
	// A measured crown width for open-standing trees in a stand (trees.md 5bs): the crown keeps to it beside its
	// neighbours, without the closed stand's shade under it. 0: off.
	float crown_room = 0.0f;
	int mask_channel = -1; // Passed to every PlantSpecies the stand methods build.
	bool needle_sprays = false;
	float near_needle_range = 30.0f; // Metres; > 0 gives placed conifers a full-needle near mesh (on by default: every feature on, the desktop tunes cost).
	// Leaf detail near, on demand (docs/ideas/trees.md 8b): metres; > 0 gives placed trees with
	// lobed or compound leaves a far mesh of simple leaves, and their species a near_mesh_source
	// that builds the full-leaf mesh when a tree first comes within this range.
	float near_leaf_range = 60.0f; // On by default (every feature on; the desktop tunes cost).
	bool far_leaves = false; // _add_leaf(): species leaves as their simple twins only.
	// Close-up leaves (trees.md 5bn): LOD 0 of the near leaves as curved blades (droop, cup, twist), flat from the first
	// LOD level, a few metres off. On by default.
	bool near_leaf_detail = true;
	// Far meshes from LOD 1 (trees.md 8d): with near_leaf_range, every broadleaf's far mesh starts
	// at the pruned, area-kept LOD 1 leaves; LOD 0 lives only in the near mesh.
	bool far_lod1 = true;
	// Instanced shoots (trees.md 9j, Paulo's pick 14 Dec): a broadleaf near mesh's leafy twigs drawn as a dozen shoot
	// prototypes placed by transform (the mesh's parts, ArrayMesh.parts), not as each leaf's own vertices. On by default.
	bool shoot_instancing = true;
	// Far meshes with instanced shoots carry three crossed opacity-micromap planes of their shoots (ArrayMesh.ray_planes,
	// PlantGenerator::add_ray_planes()): the path tracer's last level of a far tree (plant-assemblies.md step 7d). On by default.
	bool ray_planes = true;
	// Cloud and other memory-bound still shots: far meshes start one LOD level further (the second: 15% of the leaves,
	// wood from a centimetre, no bark relief), a quarter of the far memory. Off by default: the path tracer shows the
	// fine shoots' shade in a crown (an olive's lit up without them).
	bool light_far_meshes = false;
	bool skip_lods = false;
	float bark_relief = 1.0f; // Scales the displaced bark of LOD 0; 0 = plain tubes only.
	static constexpr float RELIEF_MIN_RADIUS = 0.08f; // Stems and limbs this thick get relief.
	bool rigged = false;
	int decay_class = 0; // 0 living; 1-5 deadwood decay classes (Maser et al. 1979).
	bool fallen = false; // Lying on the ground as a log.
	// Pollards and coppice (section 5l): cut back at cut_height (m; 0 never; up to 0.5 m a coppice
	// stool, above that a pollard head) every cut_cycle years, the last cut cut_since years ago
	// (-1: some time within the last cycle).
	float cut_height = 0.0f;
	int cut_cycle = 12;
	int cut_since = -1;
	// Stand building: the years since the cut that FORM_COPPICE variants spread over (a coupe's
	// age band); x < 0: the forms' own ranges.
	Vector2i coppice_ages = Vector2i(-1, -1);
	// A laid hedge (FORM_LAID_HEDGE): years since it was laid (-1 none), set per variant; laid_done
	// once the growth has laid it, so the mesh adds its stakes and binders.
	bool timber_stems = false; // Stand building: straight timber stems (coppice standards).
	int laid_since = -1;
	bool laid_done = false;
	void _lay_hedge(int p_year);
	// An olive grove tree (FORM_GROVE): pruned to an open centre (vase) on 3-4 scaffold limbs,
	// thinned and topped every other year, its old trunk split into grove_strands twisted strands
	// (0: whole). own_feet: stems keep their own feet (laid or split) under gravity bending.
	bool grove_vase = false;
	bool grove_pruned = false;
	int grove_strands = 0;
	float grove_top = 5.0f;
	bool own_feet = false;
	void _remove_subtree(int p_node);
	void _vase_prune(int p_year);
	void _grove_thin(int p_year);
	void _split_trunk();
	void _laid_hedge_props(Builder &r_bark);
	HashSet<int> sprout_roots; // First nodes of shoots grown since the last cut.
	LocalVector<int> cut_heads; // Stubs and knuckles the head is made of.
	int last_cut_year = -1000;
	HashSet<int> bolling; // The head's nodes, swollen (mesher: no taper at their ends).
	HashMap<int, int> cut_stubs; // Sawn pole stubs on the head or stool, by the year they were cut.
	HashMap<int, int> seat_cuts; // Knuckles and stool tops: how many times poles were cut from them.
	bool uprooted = false; // A fallen tree thrown with its root plate (section 5k); else snapped at the butt.
	// The root plate of an uprooted tree (section 5k): built upright about base0, then turned
	// with the stem about the hinge.
	struct RootPlate {
		bool on = false;
		Vector3 base0, hinge;
		Basis rot;
		float radius = 0.0f, thick = 0.0f, trunk_r = 0.0f;
		Vector3 to_world(const Vector3 &p_local) const { return hinge + rot.xform(base0 + p_local - hinge); }
	} plate;
	Builder soil_b; // The root plate's soil and stones (section 5k).
	bool fallen_branch = false; // Only one shed limb of the grown tree, lying on the ground.
	AABB envelope; // Clipping volume for hedges and topiary (size 0: off).
	int envelope_sprouts = 0; // Shoots a stub cut at the envelope breaks into (a flailed hedge, trees.md 5ad).
	float envelope_batter = 0.0f; // 0-1: the envelope narrows to this share less of its depth (z) at its top: an A-shaped hedge.
	bool _in_envelope(const Vector3 &p_point) const;
	float collider_radius = 0.08f; // Wood thicker than this gets collision capsules.
	int broken_tip = -1; // Stem node whose end is a broken top.
	HashSet<int> broken_ends; // Limbs that rubbed on thicker wood and snapped (_prune_collisions()).
	LocalVector<int> thinned_stubs; // A lapsed pollard's poles that died in the self-thinning.
	// The lying stem of a log or fallen limb (deadwood interface): its first node, axis ends and
	// reach from the axis along it; see _measure_lying().
	static constexpr int DEADWOOD_SAMPLES = 12;
	// A pinnate leaflet's blade over the leaflet's own half-width: the texture cuts the rest.
	static constexpr float LEAFLET_HULL = 1.25f;
	int deadwood_stem = -1;
	Vector3 deadwood_a, deadwood_b;
	float deadwood_profile[DEADWOOD_SAMPLES] = {};
	// The stem's centreline, DEADWOOD_SAMPLES points evenly along it by arc length (mesh space),
	// and the girth measured round each (to the outside of the moss).
	Vector3 deadwood_line[DEADWOOD_SAMPLES];
	float deadwood_girth[DEADWOOD_SAMPLES] = {};
	HashSet<int> hanger_bases; // First nodes of snapped limbs left hanging in the crown (_break_limbs()).
	// Old-tree features (docs/ideas/trees.md 5e): tree-related microhabitats of veteran trees.
	float veteran = 0.0f;
	int fire_scars = 0; // Old surface fires survived, each widening one catface at the foot (trees.md 5ap).
	bool kelo = false; // Dead pine weathered silver, bark shed, standing or lying for a century (trees.md 5ap).
	enum VeteranKind : uint8_t {
		VET_BASAL_HOLLOW,
		VET_ROT_HOLE,
		VET_WOODPECKER,
		VET_BURL,
		VET_EPICORMIC,
		VET_FIRE_SCAR, // A healed fire scar ("catface") at the stem's foot (trees.md 5ap).
	};
	struct VeteranFeature {
		VeteranKind kind;
		float h; // Height above the stem base (m).
		float azimuth; // Radians around the stem.
		float half_h; // Half height (m).
		float half_w; // Half width (m of girth).
		float amount; // Depth or bulge, as a share of the local radius; shoots for epicormics.
	};
	LocalVector<VeteranFeature> veteran_features;
	float head_y0 = 0.0f; // A pollard head's lowest point (world y) for its knobs and fissures; head_r 0: none.
	float head_r = 0.0f;
	int veteran_stem = -1;
	void _apply_veteran();
	void _break_limbs();
	void _ice_storm_damage();
	void _measure_lying(const Builder &p_b, int p_v0, int p_v1);
	void _root_plate(Builder &r_bark);
	// Storm breaks and windthrow at run time (section 5t): a unit fracture cap and the root plate a
	// standing tree would throw, with the tree's surface materials.
	void _storm_kit(const Ref<ArrayMesh> &p_mesh, const Array &p_static_materials);
	static void _storm_pack(Builder &r_b, bool p_flip, const String &p_name, const Ref<Material> &p_m, Array &r_out);
	Ref<StandardMaterial3D> _wood_material();
	Ref<StandardMaterial3D> _soil_material() const;
	int _main_stem() const;
	void _settle_log(float p_ground, float p_trunk_r);
	void _cut_back(bool p_first, int p_year);
	void _saw_face(const Vector3 &p_end, const Vector3 &p_dir, float p_r, float p_age, uint32_t p_seed);
	// A coppice stool's knuckle: its end is the first cut, an old sloping saw face.
	bool _coppice_lobe(int p_node) const { return cut_height > 0.0f && cut_height <= 0.5f && decay_class == 0 && !fallen && !fallen_branch && cut_heads.has(p_node); }
	float _stem_top() const;
	bool mask_invert = false;
	Color bark_color = Color(0.3f, 0.26f, 0.21f);
	Color leaf_color = Color(0.16f, 0.3f, 0.08f);

	// Generated meshes per preset and form, reused by make_species() and make_stand().
	HashMap<int64_t, TypedArray<Mesh>> mesh_cache;
	bool junction_weld = true; // Limbs welded onto their parent's bark (trees.md 2d).
	Dictionary season; // Empty: midsummer, full green leaves.
	struct LeafSeason {
		float out = 1.0f; // This year's leaves grown (0 none, 1 full size).
		float autumn = 0.0f; // Share of leaves turned.
		float fallen = 0.0f; // Share of the latest leaf crop on the ground.
		Color color; // Turned leaf colour.
		float frost = 0.0f; // Share of the leaves killed by a late frost and not yet replaced by the second flush.
		// The turned share of the leaves still on the tree.
		float season_blend() const { return fallen >= 1.0f ? 0.0f : CLAMP((autumn - fallen) / (1.0f - fallen), 0.0f, 1.0f); }
	};
	static LeafSeason _leaf_season(Preset p_preset, const Dictionary &p_season);
	HashMap<int64_t, float> crown_cache;

	LocalVector<Node> nodes;
	LocalVector<uint8_t> spurs; // Per node: carries short-shoot leaves in the mesh (not in growth).
	LocalVector<Bud> buds;
	RandomPCG rng;

	// Shadow-propagation grid (Palubicki 2009, section 4.2).
	LocalVector<float> shadow;
	Vector3i grid_size;
	Vector3 grid_origin;
	float cell = 0.5f;

	float height = 0.0f;
	float crown_radius = 0.0f;
	float crown_base = 0.0f;
	float bole_height = 0.0f;
	int leaf_count = 0;
	float leaf_area_index = 0.0f;
	static constexpr float MAX_LEAF_AREA_INDEX = 5.5f;
	static constexpr float MAX_LEAF_AREA_DENSITY = 1.5f; // m2 of leaf per m3 of crown.

public:
	static constexpr int MAX_BONES = 48;
	// WorldContracts' fire-shading listener: the leaf shaders take their fire code (_fire_shader).
	static void fire_shading_published();
	// The live shared shader for a tree shader loaded from the world cache (its meta _tree_shader_key holds the code it
	// was shared under): one Shader object per code across cached and grown trees, and its fire code when a fire publishes.
	static Ref<Shader> shared_shader_for_loaded(const Ref<Shader> &p_loaded);
	// The live bark or moss texture (shared by every generator in the process) for one in a set loaded from the
	// world cache, by its _tree_bark_texture key; the first loaded copy stands for it until a generator builds it.
	static Ref<Texture2D> shared_texture_for_loaded(const Ref<Texture2D> &p_loaded);
	// The share of a crown's lobes kept with p_leaves of its leaves on (Beer's law over leaves and wood, trees.md 8h);
	// the crown hull and VegetationField3D's far trees thin by it alike.
	static float crown_cover_share(float p_leaves);
	// Moss on bark (docs/ideas/trees.md section 5c): a tint at every LOD and a displaced moss
	// shell over the bark at LOD 0, by species, height, upper faces and decay.
	float moss_cover = 1.0f;
	float lichen_cover = 1.0f;
	float fungi_cover = 1.0f; // Bracket fungi on old and dead wood (section 5g); 0 none.
	float fruit_cover = 1.0f; // Cones, catkins and seed keys in season (section 5n); 0 none.
	float mistletoe = 1.0f; // Chance and amount of mistletoe on host species (section 5n); 0 none.
	float witches_brooms = 1.0f; // Chance and amount of witches' brooms (birches; section 5n).
	float limb_breakage = 1.0f; // Storm-snapped and hanging limbs on living trees (section 5j); 0 none.
	float stem_girth = 1.0f; // Trunk radius over the pipe model's (old-growth giants and canopy, trees.md 5an); 1 none.
	float bark_peel = 1.0f; // Dead wood sheds its bark by decay class (section 5f); 0 keeps it.
	float fire_years = -1.0f; // Years since a fire killed the crown (trees.md 5ah), -1 unburnt: the tree as it stands and regrows.
	// Placed species carry one variant per fire band (0-1, 1-3, 3-6, 6-10, 10-20 years, grown at 0.5, 2, 4.5, 8
	// and 15) after their living ones, mesh meta tree_fire_years and tree_fire_band; VegetationField3D picks by
	// WorldFire.burn_age_at (world-links.md). Off for scouts and tests that do not burn.
	bool fire_variants = true;
	// Struck tree variants (trees.md 5ax): tall stand and open forms also grow two struck variants (a fresh strike, 0.2
	// years, and one healing, 3 years) after the fire ones, mesh meta tree_lightning_years; VegetationField3D picks one
	// where WorldStand.strike_age_at has a strike (world-links.md). Off for scouts and tests that do not strike.
	bool lightning_variants = true;
	// Browsed variants (trees.md 5aw, 5az): open, sapling and understory forms also grow one browsed variant of their first
	// seed (a browse line on a grown tree, a hedged bush for a sapling), mesh meta tree_browse (the pressure it was grown
	// at); VegetationField3D picks it by WorldStand.browse_at. Off for scouts and tests that do not browse.
	bool browse_variants = true;
	// Deferred variants (trees.md 5bc): the fire, struck and browsed variants are not grown with the stand but when a
	// field first needs them (a burn, strike or browse disc over its area): a copy of this generator as set up for the
	// species (species meta _tree_variant_source) grows them on request_variants(), and the species' meshes grow by
	// them. Species meta tree_variants_deferred holds the kinds still to grow (VARIANT_FIRE | _STRIKE | _BROWSE).
	bool defer_variants = true;
	// Years since bark beetles killed the tree (trees.md 5aj), -1 none; conifers only. Under 0.6 green attack (resin
	// beads, boring dust), then the needles fade yellow to red and drop (to 2.5), grey snag with the bark falling in
	// sheets (to 6), top broken (to 12), then a stub.
	float beetle_years = -1.0f;
	// STAND_BEETLE_SPRUCE: years since the outbreak began; the spots grow and age with it.
	float beetle_outbreak = 6.0f;
	bool beetle_active = false; // This generate() grows a beetle kill.
	int beetle_band = 0;
	// Years since a storm threw or broke the tree (trees.md 5am), -1 none. A thrown tree (fallen) falls toward +X with
	// the storm, half of them with their root plates; a snag is the stump of a stem snapped low; a living tree leans
	// toward +X. Decay class from the years: 1 to 2.5 (needles green, then red, then falling), 2 to 8, 3 to 20, 4 to 40.
	float windthrow_years = -1.0f;
	// STAND_WINDTHROW: years since the storm, and the direction it blew toward (world xz): the trees lie along it.
	float windthrow_storm = 1.0f;
	Vector2 windthrow_direction = Vector2(0.92f, -0.38f);
	int windthrow_band = 0; // While a windthrow stand grows its species: 1 thrown, 2 snapped, 3 leaning survivors.
	// Years since an ice storm loaded the crown past breaking (trees.md 5be), -1 none: the leader snapped or the limbs
	// stripped by the species' susceptibility, a slender birch bent over in an arch (along mesh +X); sprouts from the
	// break after the first year.
	float ice_storm_years = -1.0f;
	// STAND_ICE_STORM: years since the storm.
	float ice_storm = 1.0f;
	int ice_band = 0; // While an ice storm stand grows its species: 1 bent, 2 broken top, 3 limbs stripped.
	// A clone's leaf-out and autumn (trees.md 5bf; aspen): x later out (+) or earlier (-), y later turning, -1..1. Stand
	// variants of aspen draw it per clone; the field gives every stem of a clone one variant (species meta clone_scale).
	Vector2 phenology_shift;
	LeafSeason _tree_leaf_season() const;
	// Set by a near build for a season band (near_season_band()): the leaf state it grows, in place of the season's.
	bool leaf_season_forced = false;
	LeafSeason leaf_season_force;
	static int _leaf_season_code(const LeafSeason &p_ls);
	int ice_damage = 0; // Set by _ice_storm_damage for the mesh meta: 0 none, 1 bent, 2 top broken, 3 limbs broken.
	int succession_band = 0; // While make_succession grows a stage: 1 the pole stage, 2 old growth's veterans, 3 stand initiation (trees.md 5aq).
	Preset last_stand_lead = PRESET_MAX; // The lead of the last make_stand().
	int wet_band = 0; // While a wet stand grows its species: 1 stilt-rooted alder, 2 old floodplain willow (trees.md 5at).
	// Beaver work (trees.md 5au): BEAVER_GNAWED a living stem gnawed round into an hourglass waist beaver_depth of its
	// radius deep; BEAVER_STUMP the stump of a felled stem, its top a gnawed cone, resprouting if a broadleaf and the
	// seed says so; BEAVER_FELLED the felled stem lying (fallen), its butt the hourglass's other cone, limbs and bark
	// taken over the years. beaver_years: since the work.
	int beaver_cut = 0;
	float beaver_years = 0.5f;
	float beaver_depth = 0.6f;
	int beaver_band = 0; // While a beaver stand grows its species: 1 gnawed, 2 stumps, 3 felled, 4 drowned snags.
	int beaver_tip = -1; // The stump's cut node (its end gets _gnaw_face).
	int beaver_now = 0; // This generate()'s beaver work (beaver_cut where it applies, else BEAVER_NONE).
	LocalVector<Vector3> beaver_axis; // The stem's axis through the gnawed waist (_beaver_waist).
	float beaver_r = 0.1f; // The stem's radius at the waist.
	bool _beaver_resprouts() const;
	static Color _beaver_wood(float p_years);
	float beaver_cut_h = 0.0f; // Height of the waist / the stump's cut over the soil.
	// Flood marks (trees.md 5av): the last flood stood flood_height (m) over the stem's foot, flood_years ago; 0 none.
	// Silt on the bark and moss below the waterline (the bark shader's silt term), wrack caught on the low limbs and
	// piled on the upstream face of the stem. The flow runs toward +X (placement turns +X downstream).
	float flood_height = 0.0f;
	float flood_years = 0.3f;
	// Glaze (trees.md 5be): mm of radial clear ice from freezing rain on the standing wood, built as geometry (a shell
	// round the bark and icicles under it) so the path tracer sees it as the raster does; 0 none.
	float glaze_mm = 0.0f;

public:
	// Near meshes in an ice storm: VegetationField3D asks for variant + NEAR_GLAZE_STRIDE x band, the band of
	// WorldWeather.glaze_at over the cell (glaze_band(): 0 under 2 mm, then 2-6, 6-12, 12-25 and 25 mm up), and the
	// near build grows that band's glaze_band_mm() as geometry.
	static constexpr int NEAR_GLAZE_STRIDE = 1 << 16;
	static int glaze_band(float p_mm) { return p_mm < 2.0f ? 0 : (p_mm < 6.0f ? 1 : (p_mm < 12.0f ? 2 : (p_mm < 25.0f ? 3 : 4))); }
	static float glaze_band_mm(int p_band) {
		static const float mm[5] = { 0.0f, 4.0f, 9.0f, 18.0f, 30.0f };
		return mm[CLAMP(p_band, 0, 4)];
	}
	// Near meshes by the local season (trees.md 5bi): the field asks for variant + NEAR_SEASON_STRIDE x
	// near_season_band(WorldWeather.season_at over the cell), 0 when the leaves there stand as in this generator's own
	// season, else 1 + the local leaf state in quarters (out, turned, fallen, frost-browned); the near build grows that
	// state. A late-frost hollow or a high slope not yet in leaf builds its own near meshes beside the green valley.
	static constexpr int NEAR_SEASON_STRIDE = NEAR_GLAZE_STRIDE * 8;
	int near_season_band(const Dictionary &p_local) const;

public:
	void _glaze_build(const Builder &p_bark, Builder &r_ice) const;
	void _glaze_surface(const Ref<ArrayMesh> &p_mesh, const Builder &p_ice, const Ref<ArrayMesh> &p_material_source, Array &r_static_materials);
	float _silt_at(const Vector3 &p_pos, const Vector3 &p_normal) const;
	void _flood_wrack();
	// Deer browse (trees.md 5aw): browse 0..1 is the browsing pressure, browse_height the reach (red deer about 1.8 m,
	// fallow 1.6, roe 1.1), browse_years how many of the last years were browsed (0: all of them). A shoot whose tip
	// ends in reach is bitten back and pushes again from the buds behind the bite (saplings hedged into bushes), and
	// the foliage in reach is eaten (the browse line); poles of the barked species are stripped more often.
	float browse = 0.0f;
	float browse_height = 1.8f;
	int browse_years = 0;
	int browse_band = 0; // While a deer wood grows its species: 1 the canopy, 2 hedged saplings.
	float _browse_keep(const Vector3 &p_pos) const; // 0 eaten .. 1 kept, for foliage at a point.
	bool browse_now = false; // This growth year is browsed.
	float browse_top = 1e6f; // The stem's top over its foot after the last browsed year (a hedged bush while in reach).
	// Nurse logs (trees.md 5aw): nurse_seedlings 0..1 brings conifer seedlings up along a rotting conifer log's top
	// (decay class 3 and on; Harmon and Franklin 1989); nurse_stilt (m) is the girth of the log a standing tree grew
	// on, now rotted away: its roots straddle the gap, which runs along X (a colonnade's tree).
	float nurse_seedlings = 0.0f;
	float nurse_stilt = 0.0f;
	int nurse_band = 0; // While a stand grows its species: 1 nurse logs, 2 trees on a rotted log.
	void _nurse_seedlings(Builder &r_bark, Builder &r_leaves);
	// A fresh lightning strike (trees.md 5ax): lightning_years since a strike that ran down the stem, -1 none (the
	// stand's own scars, section 5p, stay as they were). The strip's wood is pale when fresh and greys over a few years;
	// bark slabs and splinters lie thrown round the foot for the first two.
	float lightning_years = -1.0f;
	static Color _lightning_wood(float p_years);
	void _browse_variant_setup(int p_form);
	void _lightning_debris();
	float _fresh_strike_at(const Vector3 &p_pos, bool p_any_age = false) const; // 0..1: on a fresh strike's bare strip (no moss there); p_any_age: on a given strike's strip at any age.
	int edge_band = 0; // While make_edge grows its edge trees: 1 (trees.md 5as).
	int boreal_band = 0; // While a taiga stand grows its species: 1 narrow spruce, 2 fire-survivor pine, 3 kelo, 4 burn birch (trees.md 5ap).
	int old_growth_band = 0; // While an old-growth stand grows its species: 1 veteran giants, 2 poles, 3 giant deadwood, 4 canopy (trees.md 5an).
	static int _windthrow_class(float p_years);
	// Far thinning (trees.md 9a, Paulo's pick 19 Nov): placed trees join VegetationField3D's far tail. Each stand
	// species 5 m or larger gets a visibility range by its size (30 x its largest extent, 150-1200 m) unless it has one, and
	// meta far_widen: the field widens the survivors (the crown across, its height less) so the canopy keeps its cover as
	// the ranks thin. Off: no range set.
	bool far_thinning = true;
	mutable Ref<Texture2D> hull_sky; // _crown_hull()'s ambient occlusion: 0 to 1 over its two texels.
	bool near_build = false; // generate() on a near-mesh worker: no hull (the far mesh carries it; no texture readback off the main thread).
	// One Shader per distinct code (trees.md 8g): every species' bark, leaf and needle materials built their own Shader
	// of the same few codes, and the renderer compiles each Shader object apart (110 for 4 codes in a woodland: 2.4 GB
	// of pipelines on the first frame under the software renderer, and as many compiles on a GPU).
	static Mutex shared_shader_mutex;
	static HashMap<String, Ref<Shader>> shared_shaders;
	static Ref<Shader> _shared_shader(const String &p_code);
	// A leaf shader with fire blocks (// fire{ ... // }fire): drawn without them until a fire publishes its maps.
	static Ref<Shader> _fire_shader(const String &p_code);
	static void _give_fire_code();
	static Mutex hull_tex_mutex; // Mean opaque colour of each foliage texture, read back once (texture RID -> colour, alpha = opaque share).
	static HashMap<RID, Color> hull_tex_mean;
	// One foliage surface's one-sided area (over p_records' transforms, where it is an instanced part) and mean vertex colour,
	// as linear values and as sRGB ones made linear.
	struct FoliageSurface {
		double area = 0.0;
		Color colour = Color(1, 1, 1);
		Color colour_srgb = Color(1, 1, 1);
		void measure(const PackedVector3Array &p_verts, const PackedInt32Array &p_indices, const PackedColorArray &p_colors, const PackedFloat32Array &p_records = PackedFloat32Array(), int p_stride = 0);
	};
	// p_loose: the mesh's own leaf surface, measured as it was built. Reading it back took gigabytes on a stone pine (6.6
	// million needle triangles).
	float _leaf_underside() const; // How far a leaf's underside is paler and greyer than its top.
	Ref<ArrayMesh> _crown_hull(const Ref<ArrayMesh> &p_mesh, const FoliageSurface &p_loose) const;
	float stand_forest_shade = 0.6f; // _stand_species: the shade a stand-grown tree grows in (make_stand may lower it). // While a beetle stand grows its species: 1 the red front, 2 the grey core.
	void _grow_beetle_signs(Builder &p_bark, Builder &r_parts);
	float cork_stripped_years = -1.0f; // Cork oak: years since the last cork harvest (5aa); -1 picks by seed, 30 or more never worked.
	float _cork_strip_age() const;
	// Exposure to a prevailing wind blowing toward +X (trees.md 5q): ice and sand kill the windward
	// buds above the shelter height (flagged crowns); krummholz 0..1 turns it into the low mat of
	// the tree line. Placement turns the mesh's +X down the prevailing wind (meta tree_wind_flag).
	float wind_exposure = 0.0f;
	float krummholz = 0.0f;
	// A tree on a bank (trees.md 5q): the ground falls toward +Z at this slope (radians), and
	// bank_erosion 0..1 has washed the soil from its downhill roots, which arch exposed down the
	// face. Placement turns +Z downhill (meta tree_ground_slope).
	float ground_slope = 0.0f;
	float bank_erosion = 0.0f;
	// A tree on a cliff (trees.md 5bg): rooted in a crevice of a rock face that falls toward mesh +Z at this angle from
	// level (radians, 0 none). Grown upright and stunted, its stem is bent back over the face from a little above the
	// collar (_cliff_bend, on the skeleton), and the finished mesh is turned about its foot by the angle (_cliff_turn),
	// so collar and roots lie on the face, the stem leaves it square and curves up to lean out at cliff_lean. Limbs
	// on one side die back over a strip of dead bark (sectored dieback). Mesh meta tree_ground_slope as for banks.
	float cliff_angle = 0.0f;
	float cliff_lean = 0.0f; // Radians from vertical, out from the face, at the top of the bend.
	float cliff_dead_az = 0.0f; // Bearing (level mesh space, from +X toward +Z) of the dead sector.
	float cliff_dead = 0.0f; // Its half width, radians (0: none).
	// Sabre stems (trees.md 5bh): on a snowy slope of cliff_angle (soil, not rock) every basal stem's foot is swept
	// this far further down the slope than square to it (radians, 0 none), then turns up to cliff_lean.
	float cliff_sweep = 0.0f;
	// Avalanche survivors (trees.md 5bh): impact scars on the upslope face (mesh -X), this many years old (-1 none).
	float avalanche_scars = -1.0f;
	void _cliff_bend();
	void _cliff_turn(Builder &r_b) const;
	// Stilt roots (trees.md 5at): an alder on a tussock in a carr whose peat sank round it stands on its roots, which
	// arch down this far (m) from the foot to the ground. The mesh's ground is at -stilt_height under the root tips;
	// placement raises the instance by it (mesh meta tree_base_lift).
	float stilt_height = 0.0f;
	// A stone the roots drape over (trees.md 5q): radius in metres (0: none), beside the stem on
	// its +Z side, half in the soil; the generator builds it (surface "soil").
	float root_stone = 0.0f;
	struct RootStone {
		bool on = false;
		Vector3 c; // Centre.
		Vector3 r; // Half extents along x, y, z.
		float ground = 0.0f;
		float root_top = 0.0f;
		// The stone's own mesh (RockGenerator, when the rocks module is in), fitted to c and r:
		// counter-clockwise like the root plate, COLOR.r its cavity. Empty: a noise ellipsoid.
		PackedVector3Array verts;
		PackedVector3Array normals;
		PackedFloat32Array cavity;
		PackedInt32Array indices;
		// Its top above the ground on a gn x gn grid over c.xz +- r.xz, for the roots' drape.
		LocalVector<float> top;
		int gn = 0;
	} stone;
	bool storm_kit = true; // Rigged trees carry a fracture cap and a root plate for storm breaks (section 5t).
	float bark_chevrons = 1.0f; // Branch-scar chevrons below shed limbs on smooth and papery bark (section 5r); 0 none.
	float bark_wounds = 1.0f; // How often living stems carry lightning scars, frost cracks, stripping (section 5p); 0 none.
	bool compress_vertices = true; // Godot's compressed vertex format: 33% less vertex memory, 20% rigged (section 4).
	Climber climber = CLIMBER_NONE;
	float shed_radius_max = 0.14f; // Thickest limb _shed_branch() picks (FORM_STICKS: 4 cm).
	float climber_cover = 0.6f;
	float _moss_amount() const;
	// The surface roots of the last generate(), for the moss: bare bark on their upper faces,
	// moss in the crotches between them (trees.md 5d).
	struct FootRoots {
		bool on = false;
		Vector3 axis;
		float trunk_r = 0.0f;
		float width = 0.0f; // Half width of a root's top (m).
		LocalVector<float> az, len, bend;
	} foot_roots;
	float _moss_at(const Vector3 &p_pos, const Vector3 &p_normal, float p_ground, float p_amount, bool p_clamp = true) const;
	float _tussock_y(float p_d) const;
	void _build_tussock(Builder &r_b) const;
	static constexpr float MOSS_SHELL_MIN_RADIUS = 0.05f;
	static constexpr float BARK_TILE = 0.4f; // Metres of bark one texture tile covers.
	static constexpr float LICHEN_TILE = 0.6f; // Metres of bark the lichen layer's tile covers.
	static constexpr int RIG_STRIDE = 19;
	// Rig record layout (Mesh meta "tree_rig", RIG_STRIDE floats per bone).
	enum RigField {
		RIG_PARENT,
		RIG_PIVOT_X,
		RIG_PIVOT_Y,
		RIG_PIVOT_Z,
		RIG_CENTROID_X, // Drag centroid of the carried load, relative to the pivot.
		RIG_CENTROID_Y,
		RIG_CENTROID_Z,
		RIG_AREA, // m2, effective frontal area of the carried wood and foliage.
		RIG_STIFFNESS, // N m per radian.
		RIG_INERTIA, // kg m2 about the pivot.
		RIG_ZETA,
		RIG_RADIUS,
		RIG_LENGTH,
		RIG_DIR_X,
		RIG_DIR_Y,
		RIG_DIR_Z,
		RIG_GROUP, // First bone of its stem (segments sway as one mode), else the bone itself.
		RIG_MASS, // kg carried.
		// The share of its parent's bend the bone's pivot takes: the parent's rotation where it forks off (Euler-Bernoulli,
		// the integral of M / E I from the parent's base to the fork), 1 at the parent's tip.
		RIG_ATTACH,
	};

private:
	int shed_count = 0;
	int collision_prunes = 0;
	int collision_deflects = 0;
	uint64_t generation_usec = 0;

	void _set_north_american(Preset p_preset);
	float _rand(float p_from, float p_to) { return Math::lerp(p_from, p_to, rng.randf()); }
	Vector3 _random_unit();
	float _lambda(int p_year) const;
	float _internode_length(int p_year) const;
	int _add_node(int p_parent, const Vector3 &p_start, const Vector3 &p_dir, float p_length, int p_order, int p_year, bool p_main);
	void _add_lateral_buds(int p_node, float &r_roll, bool p_end_of_shoot);
	Vector3 _bud_direction(const Vector3 &p_axis, float p_roll);

	void _build_shadow_grid(int p_year);
	void _build_light_grid(float p_room);
	LocalVector<float> crowding; // Leaf area in each grid cell, as a share of the densest a crown grows.
	bool _spur_lives(const Node &p_n, int p_year) const;
	bool measured_light = false; // Growing under _build_light_grid()'s light, set by generate().
	_FORCE_INLINE_ int _cell_index(const Vector3i &p_c) const { return (p_c.y * grid_size.z + p_c.z) * grid_size.x + p_c.x; }
	Vector3i _cell_of(const Vector3 &p_pos) const;
	float _shadow_at(const Vector3 &p_pos) const;
	Vector3 _best_lit_direction(const Vector3 &p_pos, const Vector3 &p_dir) const;

	float _nurse_scrub_height() const;
	void _grow_year(int p_year);
	float _gorse_spine_area() const;
	void _shed(int p_year);
	void _compute_radii();
	void _fit_trunk_allometry(); // Stem to measured height-diameter data and uniform-stress form (trees.md 8i).
	void _bend_under_gravity();
	void _prune_collisions();
	void _measure();

	static Vector3 _leaf_tint(const Vector3 &p_base);
	void _add_leaf(Builder &r_b, const Vector3 &p_base, const Vector3 &p_out, const Vector3 &p_up, float p_size, const Color &p_color);
	// Species leaves (docs/ideas/trees.md section 2b): the detailed blade at LOD 0 and for the
	// path tracer, a simple lens of the same area (its twin) at the coarser levels.
	void _add_blade(Builder &r_b, const Vector3 &p_start, const Vector3 &p_along, const Vector3 &p_side, const Vector3 &p_n, float p_length, float p_half_width, int p_steps, int p_lobes, float p_depth, const Color &p_color, bool p_round = false, float p_shape = 0.75f);
	Builder leaf_twins;
	HashMap<int, Vector4i> leaf_twin_of; // Leaf part index -> its twin's indices and vertices in leaf_twins.
	// Close-up leaves (trees.md 5bn): the near mesh's leaves curved at LOD 0, a flat copy of each for the LOD levels.
	Builder leaf_flats;
	HashMap<int, Vector4i> leaf_flat_of; // Leaf part index -> its flat copy's indices and vertices in leaf_flats.
	Builder *detail_leaves = nullptr; // The builder whose leaves get the close-up blades (the build's own leaves).
	bool blade_detail = false; // _add_blade(): the curved close-up blade.
	bool blade_card = false; // _add_blade(): a leaf card, full width at every row, cut by the scan's alpha.
	bool species_leaf_forms = true; // Off for climbers' leaves.
	int twin_scale_preset = -1;
	float twin_scale = 1.0f;
	float twin_scale_width = 0.0f;
	float _twin_area_scale();
	int card_scale_preset = -1;
	float card_scale = 1.0f;
	float card_scale_width = 0.0f;
	float _card_scale();
	void _add_species_blade(Builder &r_b, const Vector3 &p_start, const Vector3 &p_along, const Vector3 &p_side, const Vector3 &p_n, float p_size, float p_hw, float p_slot_area, const Color &p_color);
	uint32_t compound_slot = 0;
	Ref<Texture2D> leaf_texture;
	Ref<Texture2D> _leaf_texture();
	static Ref<Image> _leaf_venation_image(); // _leaf_texture's venation factor, without mipmaps.
	// The leaves' albedo: the preset's scanned leaf atlas, or the procedural venation.
	Ref<Texture2D> _leaf_albedo();
	// The atlas column the next blades take (_add_leaf sets it per leaf; -1: the whole texture).
	int blade_col = -1;
	Ref<Texture2D> leaflet_texture;
	Ref<Texture2D> leaflet_entire_texture;
	Ref<Texture2D> _leaflet_texture();
	void _add_needle(Builder &r_b, const Vector3 &p_base, const Vector3 &p_out, float p_size, const Color &p_color);
	void _add_spine(Builder &r_b, const Vector3 &p_base, const Vector3 &p_out, float p_size, const Color &p_color, uint32_t p_hash, bool p_branched);
	float fire_crown[6] = {}; // The last mesh's foliage height quantiles and stem diameter (VegetationFire::tree_killed).
	void _fire_crown(const Builder &p_leaves);
	void _add_jointed_twig(Builder &r_b, const Vector3 &p_base, const Vector3 &p_out, float p_size, const Color &p_color, uint32_t p_hash);
	void _add_spray(Builder &r_b, const Vector3 &p_base, const Vector3 &p_dir, float p_length, float p_half_width, const Vector3 &p_side, const Color &p_color);
	Ref<Texture2D> spray_texture; // Built on first use; per generator so it never outlives the renderer.
	Ref<Texture2D> _spray_texture();
public:
	// Bark (docs/ideas/trees.md section 2a): one tileable procedural set per bark family.
	enum BarkKind {
		BARK_SMOOTH,
		BARK_FURROWED,
		BARK_PLATED,
		BARK_SCALY,
		BARK_FLAKING,
		BARK_PAPERY,
		BARK_LENTICELLED, // Hazel: glossy, pale lenticels, thin peeling skin.
		BARK_PINEA, // Stone pine: long flat grey-brown plates, orange-red fissures.
		BARK_CORK, // Cork oak: thick, deep, spongy grey-buff ridges.
		BARK_PINASTER, // Maritime pine: thick dark plates a hand or two across, deep furrows, dull red-brown at their floor.
		BARK_MAX,
	};
	// For instanced bark detail (plates, flakes; ground detail, tree_bark_detail): a preset's bark
	// family, and the displaced relief LOD 0's near trunk carries at a point of a stem (metres along
	// the outward normal, 0 on plate tops, negative in the furrows), so placed pieces sit on the
	// plates and keep out of the furrows. p_around radians round the stem from its tube frame,
	// p_along metres up it, p_radius the stem's radius there. p_seed 0 samples LOD 0's own tile
	// mapping; any other seed slides the tile (as LOD 0's slow world-space twist does) for callers
	// that do not follow one trunk. Thread-safe.
	static BarkKind bark_kind_for_preset(int p_preset);
	static float bark_height(BarkKind p_kind, float p_around, float p_along, float p_radius, int p_seed = 0);

private:
	struct BarkSet {
		Ref<Texture2D> albedo;
		Ref<Texture2D> normal;
		Ref<Texture2D> roughness;
		Ref<Image> height; // Metres of relief over the tile, for displaced near trunks.
		float relief_gain = 0.0f; // Metres the displaced near tube is closer to the relief than a smooth one.
		float relief_along = 0.05f; // Metres between the displaced tube's rings.
		float relief_floor = 0.0f; // The height map's lowest value (metres, the deepest furrow).
	};
	BarkSet bark_sets[BARK_MAX];
	BarkSet moss_set;
	// The bark and moss sets depend on the bark kind alone: built once in the process and shared by
	// every generator (each new generator rebuilt them, about half a second a kind).
	static constexpr int SHARED_MOSS = BARK_MAX; // The slots after the barks'.
	static constexpr int SHARED_LICHEN = BARK_MAX + 1; // One texture, as its albedo.
	static constexpr int SHARED_SLOTS = BARK_MAX + 2;
	static BarkSet shared_bark_sets[SHARED_SLOTS];
	static Mutex shared_bark_mutex;
	static Ref<Texture2D> loaded_bark_textures[SHARED_SLOTS * 3]; // Copies from loaded sets, by _tree_bark_texture.
	static bool _shared_bark_get(int p_slot, BarkSet &r_set);
	static void _shared_bark_put(int p_slot, BarkSet &r_set);
	const BarkSet &_moss_set();
	static BarkKind _bark_kind(Preset p_preset);
	static float _bark_depth(BarkKind p_kind, float p_radius); // Share of a mature bole's bark depth.
	static void _tube(Builder &r_b, const LocalVector<Vector3> &p_points, const LocalVector<float> &p_radii, int p_sides, float p_v0, const Color &p_color, const Image *p_height = nullptr, float p_relief = 0.0f, float p_girth_r = -1.0f, bool p_soil_fade = true, BarkKind p_kind = BARK_SMOOTH, float p_relief_r = 0.0f);
	static float _bark_tile_of(BarkKind p_kind) { return p_kind == BARK_CORK ? 1.2f : (p_kind == BARK_PINASTER ? 1.8f : BARK_TILE); } // Metres one tile of this family covers.
	float _bark_tile() const { return _bark_tile_of(_bark_kind(preset)); }
	static float _bark_headroom(BarkKind p_kind);
	void _wind_flag();
	void _bank_shear(Builder &r_b, bool p_drape) const;
	void _plan_root_stone_rock();
	float _root_stone_top(float p_x, float p_z) const;
	void _build_root_stone(Builder &r_b) const;
	const BarkSet &_bark_set(BarkKind p_kind);
	void _mark_spurs(int p_year);
	Ref<ArrayMesh> _build_mesh();
	// Climbers (docs/ideas/trees.md section 5b): stems grown over the host's bark, in its bark
	// surface and skinned to its bones; leaves in its leaf surface and published as points.
	struct Support {
		LocalVector<Vector3> pts;
		LocalVector<float> rad;
		LocalVector<int> bone;
		bool stem = false;
	};
	LocalVector<Support> supports;
	PackedFloat32Array climber_leaves;
	static constexpr int CLIMBER_LEAF_FLOATS = 13; // Mesh meta tree_climber_leaves, per leaf.
	float climber_stem_age = 0.0f; // The stem the next climber leaf grows on: age 0-1 (meta float 11).
	float climber_stem_up = 0.0f; // How far up that stem the leaf is, 0-1 (meta float 12).
	void _grow_climbers(Builder &r_bark, Builder &r_leaves);
	void _climber_stem(Builder &r_bark, const LocalVector<Vector3> &p_path, const LocalVector<int> &p_bones, float p_r0, float p_r1, const Color &p_color);
	void _climber_leaf(Builder &r_leaves, const Vector3 &p_at, const Vector3 &p_out, const Vector3 &p_normal, float p_size, int p_bone, const Color &p_color);
	enum Form {
		FORM_OPEN,
		FORM_STAND,
		FORM_SAPLING, // Advance regeneration: the stand-grown form at a fifth of its age.
		FORM_SNAG, // Standing dead, decay classes 2-4 over the variants.
		FORM_LOG, // Fallen dead, decay classes 2-4.
		FORM_BRANCH, // A shed limb on the ground (coarse woody debris under the logs' size).
		FORM_STICKS, // Small shed branches, 1-4 cm, scattered densely between the plants.
		FORM_UNDERSTORY, // A shrub grown in a stand's shade: taller, thinner, fewer leaves.
		FORM_COPPICE, // Cut to a stool on a cycle: a grown coupe, 4-9 years since the cut.
		FORM_COPPICE_YOUNG, // A coupe cut 1-3 years ago: a stool of short rods.
		FORM_POLLARD, // Cut at head height: willow on a short cycle, others lapsed for decades.
		FORM_FLAGGED, // Open-grown in a hard prevailing wind: limbs on the lee side (section 5q).
		FORM_KRUMMHOLZ, // The tree line's low wind- and snow-shorn mat (section 5q).
		FORM_BANK, // On a stream bank or gorge side: variants over slopes 0 to 0.85 rad, roots eroded (section 5q).
		FORM_THICKET, // Heath shrubs grown into one: wider than tall, flat-topped (section 5u).
		FORM_OLD, // A heath shrub near the end of its life: leggy, leaning out, its centre dead and grey (5u).
		FORM_HEDGE, // A two-metre segment of a cut field hedge, A-shaped or boxed by variant (5ad).
		FORM_LAID_HEDGE, // A two-metre segment of a hand-laid hedge: pleachers, stakes, binders (trees.md, "Laid hedges").
		FORM_GROVE, // A cultivated olive in a grove: open-centre pruning, the old trunk split into twisted strands (trees.md, "Ancient olive").
		FORM_CLIFF, // Rooted in a crevice of a rock face: variants over faces of 57 to 86 degrees (trees.md 5bg).
		FORM_SABRE, // Snow-bent on a slope: every stem's foot swept downslope, then up (sabre stems; trees.md 5bh).
		FORM_MAX,
	};
	Ref<PlantSpecies> _stand_species(Preset p_preset, bool p_stand_grown, int p_variants, Form p_form = FORM_OPEN);
	// One variant's state in a stand species: seed, decay and climber.
	void _setup_variant(Preset p_preset, Form p_form, int p_variant, int p_base_seed, float p_base_cover);
	// Near meshes on demand: one source (a copy of the generator as set up for the species) per
	// species key, shared by every PlantSpecies of that key and kept alive by them.
	HashMap<int, Ref<TreeGenerator>> near_sources;
	void _copy_generation_state(const TreeGenerator &p_from);
	int near_key = -1;
	Form near_form = FORM_OPEN;
	// A conifer's full-needle near source (trees.md 8g): grows every needle as geometry (no sprays, no LOD copies) for
	// its living variants; its fire, struck and browsed variants keep their far mesh near.
	bool near_needles = false;
	int near_base_seed = 0;
	float near_base_cover = 0.0f;
	HashMap<int, ObjectID> near_built; // Variant -> mesh, held only by its users (the field's cells).
	Ref<ArrayMesh> near_ready; // A finished mesh not yet handed out.
	int near_ready_variant = -1;
	WorkerThreadPool::TaskID near_task = WorkerThreadPool::INVALID_TASK_ID;
	int near_task_variant = -1;
	Ref<ArrayMesh> near_result;
	TypedArray<Array> near_surfaces; // Its surfaces' arrays while it grows, for its sway bounds.
	TypedArray<Mesh> near_far_meshes; // The species' far meshes, whose materials a near mesh shares.
	TypedArray<Mesh> near_fire_meshes; // Its fire band variants, after near_living living ones in the species.
	TypedArray<Mesh> near_strike_meshes; // Its struck variants, after the fire ones (near_fire_count of them).
	TypedArray<Mesh> near_browse_meshes; // Its browsed variants, after the struck ones (near_strike_count of them).
	int near_strike_count = 0;
	int near_living = 0;
	int near_fire_count = 0;
	HashMap<int, TypedArray<Mesh>> fire_cache;
	HashMap<int, TypedArray<Mesh>> strike_cache;
	HashMap<int, TypedArray<Mesh>> browse_cache;
	// Deferred variants: the grown kinds of one species key (on its variant source copy).
	TypedArray<Mesh> _variant_kind_meshes(int p_kind, Preset p_preset, Form p_form, int p_base_seed, float p_base_cover, const Vector3 &p_first_crown);
	HashMap<int64_t, Ref<TreeGenerator>> variant_sources;
	Vector3 variant_first_crown;
	bool variant_far_leaves = false;
	int variant_kinds = 0; // What this species key can grow.
	int variant_built = 0;
	int variant_task_kinds = 0;
	TypedArray<Mesh> variant_meshes[3]; // Fire, struck, browsed.
	WorkerThreadPool::TaskID variant_task = WorkerThreadPool::INVALID_TASK_ID;
	bool variant_task_sync = false;
	static void _variant_task(void *p_self);
	Ref<ArrayMesh> material_source;
	static void _near_task(void *p_self);
	// Near meshes building at once, over every generator (a beech's peaks near 2 GB while it builds): the field
	// asks for all of them on its first frame. Cap: near_build_limit, 0 picks a core in four (at least one).
	static SafeNumeric<int> near_building;
	static int near_build_limit;
	static int _near_limit();

protected:
	static void _bind_methods();
	// A near or variant source (a copy of the generator as set up for one species key) stores its copied state, so a
	// species saved with it (the plant set world cache) loads back a source that grows the same meshes.
	bool _set(const StringName &p_name, const Variant &p_value);
	bool _get(const StringName &p_name, Variant &r_ret) const;
	void _get_property_list(List<PropertyInfo> *p_list) const;
	Dictionary _source_state() const;
	void _restore_source_state(const Dictionary &p_state);

public:
	void set_preset(Preset p_preset);
	Preset get_preset() const { return preset; }
	void set_seed(int p_seed) { seed = p_seed; }
	int get_seed() const { return seed; }
	void set_param(Param p_param, float p_value);
	float get_param(Param p_param) const;
	void set_phyllotaxis(Phyllotaxis p_phyllotaxis) { phyllotaxis = p_phyllotaxis; }
	Phyllotaxis get_phyllotaxis() const { return phyllotaxis; }
	void set_forest_shade(float p_shade) { forest_shade = p_shade; }
	void set_edge_open(float p_open) { edge_open = CLAMP(p_open, 0.0f, 1.0f); }
	float get_edge_open() const { return edge_open; }
	float get_forest_shade() const { return forest_shade; }
	void set_forest_spacing(float p_spacing) { forest_spacing = p_spacing; }
	float get_forest_spacing() const { return forest_spacing; }
	void set_mask_channel(int p_channel) { mask_channel = CLAMP(p_channel, -1, 3); }
	int get_mask_channel() const { return mask_channel; }
	void set_near_needle_range(float p_range) { near_needle_range = MAX(p_range, 0.0f); }
	void set_near_leaf_range(float p_range) {
		near_leaf_range = MAX(p_range, 0.0f);
		mesh_cache.clear();
		near_sources.clear();
	}
	float get_near_leaf_range() const { return near_leaf_range; }
	void set_shoot_instancing(bool p_on) { shoot_instancing = p_on; }
	bool get_shoot_instancing() const { return shoot_instancing; }
	void set_ray_planes(bool p_on) { ray_planes = p_on; }
	bool get_ray_planes() const { return ray_planes; }
	void set_near_leaf_detail(bool p_on) {
		near_leaf_detail = p_on;
		mesh_cache.clear();
		near_sources.clear();
	}
	bool get_near_leaf_detail() const { return near_leaf_detail; }
	void set_far_lod1(bool p_on) {
		far_lod1 = p_on;
		mesh_cache.clear();
		near_sources.clear();
	}
	bool get_far_lod1() const { return far_lod1; }
	// For PlantSpecies.near_mesh_source: the full-leaf mesh of one variant (index into the
	// species' meshes), or null while it is being built on a worker thread.
	Ref<Mesh> request_near_mesh(int p_key, int p_variant);
	// Deferred variants (on a species' _tree_variant_source): grows the kinds asked for (p_wait: here and now, else on a
	// worker, collected by a later call) and appends what is grown to the species (and to its near source's lists) in the
	// stand's order. Returns the kinds it still lacks; main thread only.
	int request_variants(const Ref<PlantSpecies> &p_species, int p_kinds, bool p_wait = true);
	enum VariantKind {
		VARIANT_FIRE = 1,
		VARIANT_STRIKE = 2,
		VARIANT_BROWSE = 4,
	};
	int get_near_mesh_count() const;
	float get_near_needle_range() const { return near_needle_range; }
	void set_bark_relief(float p_relief) { bark_relief = MAX(p_relief, 0.0f); }
	float get_bark_relief() const { return bark_relief; }
	void set_needle_sprays(bool p_sprays) { needle_sprays = p_sprays; }
	bool get_needle_sprays() const { return needle_sprays; }
	void set_decay_class(int p_class) { decay_class = CLAMP(p_class, 0, 5); }
	int get_decay_class() const { return decay_class; }
	void set_fallen(bool p_fallen) { fallen = p_fallen; }
	bool is_fallen() const { return fallen; }
	void set_uprooted(bool p_uprooted) { uprooted = p_uprooted; }
	void set_cut_height(float p_height) { cut_height = MAX(p_height, 0.0f); }
	float get_cut_height() const { return cut_height; }
	void set_cut_cycle(int p_years) { cut_cycle = MAX(p_years, 2); }
	int get_cut_cycle() const { return cut_cycle; }
	void set_cut_since(int p_years) { cut_since = p_years; }
	int get_cut_since() const { return cut_since; }
	bool is_uprooted() const { return uprooted; }
	void set_climber(Climber p_climber) { climber = p_climber; }
	Climber get_climber() const { return climber; }
	void set_climber_cover(float p_cover) { climber_cover = CLAMP(p_cover, 0.0f, 1.0f); }
	float get_climber_cover() const { return climber_cover; }
	void set_compress_vertices(bool p_enable) { compress_vertices = p_enable; }
	void set_light_far_meshes(bool p_on) { light_far_meshes = p_on; }
	bool get_light_far_meshes() const { return light_far_meshes; }
	static void set_near_build_limit(int p_limit) { near_build_limit = MAX(p_limit, 0); }
	static int get_near_build_limit() { return near_build_limit; }
	// Near meshes building now over every generator: wait for 0 (keep drawing frames) before quitting, or the
	// exit can free a source while its build runs.
	static int get_near_builds() { return near_building.get(); }
	bool is_compress_vertices() const { return compress_vertices; }
	void set_moss_cover(float p_cover) { moss_cover = MAX(p_cover, 0.0f); }
	float get_moss_cover() const { return moss_cover; }
	void set_lichen_cover(float p_cover) { lichen_cover = MAX(p_cover, 0.0f); }
	float get_lichen_cover() const { return lichen_cover; }
	void set_bark_peel(float p_peel) { bark_peel = MAX(p_peel, 0.0f); }
	void set_fire_years(float p_years) { fire_years = p_years < 0.0f ? -1.0f : p_years; }
	void set_fire_variants(bool p_on) { fire_variants = p_on; }
	void set_lightning_variants(bool p_on) { lightning_variants = p_on; }
	bool get_lightning_variants() const { return lightning_variants; }
	void set_browse_variants(bool p_on) { browse_variants = p_on; }
	void set_defer_variants(bool p_on) { defer_variants = p_on; }
	bool get_defer_variants() const { return defer_variants; }
	bool get_browse_variants() const { return browse_variants; }
	void set_beetle_years(float p_years) { beetle_years = p_years < 0.0f ? -1.0f : p_years; }
	float get_beetle_years() const { return beetle_years; }
	void set_beetle_outbreak(float p_years) { beetle_outbreak = MAX(p_years, 0.0f); }
	float get_beetle_outbreak() const { return beetle_outbreak; }
	void set_windthrow_years(float p_years) { windthrow_years = p_years < 0.0f ? -1.0f : p_years; }
	void set_ice_storm_years(float p_years) { ice_storm_years = p_years < 0.0f ? -1.0f : p_years; }
	float get_ice_storm_years() const { return ice_storm_years; }
	void set_ice_storm(float p_years) { ice_storm = MAX(p_years, 0.0f); }
	// With ice_storm_years: 0 the species' odds, or 1 bent, 2 top broken, 3 limbs broken (a stand's bands set it).
	void set_ice_storm_damage(int p_kind) { ice_band = CLAMP(p_kind, 0, 3); }
	int get_ice_storm_damage() const { return ice_band; }
	float get_ice_storm() const { return ice_storm; }
	float get_windthrow_years() const { return windthrow_years; }
	void set_far_thinning(bool p_on) { far_thinning = p_on; }
	bool get_far_thinning() const { return far_thinning; }
	void set_windthrow_storm(float p_years) { windthrow_storm = MAX(p_years, 0.0f); }
	float get_windthrow_storm() const { return windthrow_storm; }
	void set_windthrow_direction(const Vector2 &p_dir) { windthrow_direction = p_dir.length_squared() > 1e-8f ? p_dir.normalized() : Vector2(1, 0); }
	Vector2 get_windthrow_direction() const { return windthrow_direction; }
	bool get_fire_variants() const { return fire_variants; }
	void set_cork_stripped_years(float p_years) { cork_stripped_years = MAX(p_years, -1.0f); }
	float get_cork_stripped_years() const { return cork_stripped_years; }
	void set_root_stone(float p_v) { root_stone = CLAMP(p_v, 0.0f, 2.0f); }
	float get_root_stone() const { return root_stone; }
	void set_cliff_angle(float p_v) { cliff_angle = CLAMP(p_v, 0.0f, 1.55f); }
	float get_cliff_angle() const { return cliff_angle; }
	void set_cliff_lean(float p_v) { cliff_lean = CLAMP(p_v, 0.0f, 0.8f); }
	float get_cliff_lean() const { return cliff_lean; }
	void set_cliff_dieback(float p_v) { cliff_dead = CLAMP(p_v, 0.0f, 1.6f); }
	void set_cliff_sweep(float p_v) { cliff_sweep = CLAMP(p_v, 0.0f, 1.2f); }
	float get_cliff_sweep() const { return cliff_sweep; }
	void set_avalanche_scars(float p_v) { avalanche_scars = p_v < 0.0f ? -1.0f : MIN(p_v, 200.0f); }
	float get_avalanche_scars() const { return avalanche_scars; }
	float get_cliff_dieback() const { return cliff_dead; }
	void set_ground_slope(float p_v) { ground_slope = CLAMP(p_v, 0.0f, 1.2f); }
	float get_ground_slope() const { return ground_slope; }
	void set_bank_erosion(float p_v) { bank_erosion = CLAMP(p_v, 0.0f, 1.0f); }
	void set_stilt_height(float p_v) { stilt_height = CLAMP(p_v, 0.0f, 1.5f); }
	void set_glaze_mm(float p_v) { glaze_mm = CLAMP(p_v, 0.0f, 60.0f); }
	float get_glaze_mm() const { return glaze_mm; }
	void set_flood_height(float p_v) { flood_height = CLAMP(p_v, 0.0f, 6.0f); }
	float get_flood_height() const { return flood_height; }
	void set_flood_years(float p_v) { flood_years = CLAMP(p_v, 0.0f, 30.0f); }
	float get_flood_years() const { return flood_years; }
	void set_browse(float p_v) { browse = CLAMP(p_v, 0.0f, 1.0f); }
	float get_browse() const { return browse; }
	void set_browse_height(float p_v) { browse_height = CLAMP(p_v, 0.3f, 3.0f); }
	float get_browse_height() const { return browse_height; }
	void set_browse_years(int p_v) { browse_years = CLAMP(p_v, 0, 300); }
	int get_browse_years() const { return browse_years; }
	void set_nurse_seedlings(float p_v) { nurse_seedlings = CLAMP(p_v, 0.0f, 1.0f); }
	float get_nurse_seedlings() const { return nurse_seedlings; }
	void set_nurse_stilt(float p_v) { nurse_stilt = CLAMP(p_v, 0.0f, 1.5f); }
	void set_lightning_years(float p_v) { lightning_years = p_v < 0.0f ? -1.0f : MIN(p_v, 60.0f); }
	float get_lightning_years() const { return lightning_years; }
	float get_nurse_stilt() const { return nurse_stilt; }
	void set_beaver_cut(int p_v) { beaver_cut = CLAMP(p_v, 0, 3); }
	int get_beaver_cut() const { return beaver_cut; }
	void set_beaver_years(float p_v) { beaver_years = CLAMP(p_v, 0.0f, 60.0f); }
	float get_beaver_years() const { return beaver_years; }
	void set_beaver_depth(float p_v) { beaver_depth = CLAMP(p_v, 0.05f, 0.95f); }
	float get_beaver_depth() const { return beaver_depth; }
	float get_stilt_height() const { return stilt_height; }
	float get_bank_erosion() const { return bank_erosion; }
	void set_wind_exposure(float p_v) { wind_exposure = CLAMP(p_v, 0.0f, 1.0f); }
	float get_wind_exposure() const { return wind_exposure; }
	void set_krummholz(float p_v) { krummholz = CLAMP(p_v, 0.0f, 1.0f); }
	float get_krummholz() const { return krummholz; }
	void set_bark_wounds(float p_wounds) { bark_wounds = MAX(p_wounds, 0.0f); }
	float get_bark_wounds() const { return bark_wounds; }
	void set_storm_kit(bool p_on) { storm_kit = p_on; }
	bool get_storm_kit() const { return storm_kit; }
	static Array build_storm_plate(const PackedFloat32Array &p_storm);
	void set_bark_chevrons(float p_amount) { bark_chevrons = CLAMP(p_amount, 0.0f, 2.0f); }
	float get_bark_chevrons() const { return bark_chevrons; }
	void set_fungi_cover(float p_cover) { fungi_cover = MAX(p_cover, 0.0f); }
	float get_fungi_cover() const { return fungi_cover; }
	void set_fruit_cover(float p_cover) { fruit_cover = MAX(p_cover, 0.0f); }
	float get_fruit_cover() const { return fruit_cover; }
	void set_mistletoe(float p_amount) { mistletoe = MAX(p_amount, 0.0f); }
	float get_mistletoe() const { return mistletoe; }
	void set_witches_brooms(float p_amount) { witches_brooms = MAX(p_amount, 0.0f); }
	float get_witches_brooms() const { return witches_brooms; }
	void set_limb_breakage(float p_breakage) { limb_breakage = MAX(p_breakage, 0.0f); }
	float get_limb_breakage() const { return limb_breakage; }
	float get_bark_peel() const { return bark_peel; }
	float get_fire_years() const { return fire_years; }
	void set_fallen_branch(bool p_fallen_branch) { fallen_branch = p_fallen_branch; }
	bool is_fallen_branch() const { return fallen_branch; }
	void set_envelope(const AABB &p_envelope) { envelope = p_envelope; }
	AABB get_envelope() const { return envelope; }
	void set_collider_radius(float p_radius) { collider_radius = MAX(p_radius, 0.0f); }
	float get_collider_radius() const { return collider_radius; }
	PackedFloat32Array get_collision_capsules() const { return _collider_data(); }
	void set_rigged(bool p_rigged) { rigged = p_rigged; }
	bool is_rigged() const { return rigged; }
	int get_bone_count() const { return rig.size(); }
	void set_mask_invert(bool p_invert) { mask_invert = p_invert; }
	bool get_mask_invert() const { return mask_invert; }
	void set_bark_color(const Color &p_color) { bark_color = p_color; }
	Color get_bark_color() const { return bark_color; }
	void set_leaf_color(const Color &p_color) { leaf_color = p_color; }
	Color get_leaf_color() const { return leaf_color; }
	static Dictionary get_leaf_form(Preset p_preset);
	// Phenology from the shared season state (WeatherMap3D.get_season()): leaf_out, autumn,
	// fallen_fraction and autumn_color for one species. docs/ideas/trees.md 2c.
	static Dictionary get_leaf_season(Preset p_preset, const Dictionary &p_season);
	// One detached leaf (or needle fascicle) at true size with the canopy's leaf material, for
	// falling and blown leaves; and its flight figures.
	// The most a shoot's shaders (a part's mesh, ArrayMesh.parts) can move a vertex, in the mesh's units: its leaves'
	// flutter. Negative: a material here is not TreeGenerator's, so not known.
	static float get_shoot_displacement(const Ref<Mesh> &p_mesh);
	static Ref<ArrayMesh> make_leaf_mesh(Preset p_preset, const Dictionary &p_season = Dictionary(), int p_variant = 0);
	static Dictionary get_leaf_physics(Preset p_preset);
	void set_season(const Dictionary &p_season) {
		season = p_season;
		mesh_cache.clear();
	}
	Dictionary get_season() const { return season; }
	void set_junction_weld(bool p_on) {
		junction_weld = p_on;
		mesh_cache.clear();
	}
	bool get_junction_weld() const { return junction_weld; }
	void set_climber_plant_leaves(bool p_on) {
		climber_plant_leaves = p_on;
		mesh_cache.clear();
	}
	bool get_climber_plant_leaves() const { return climber_plant_leaves; }
	void set_leaf_flutter(float p_amount) {
		leaf_flutter = MAX(p_amount, 0.0f);
		mesh_cache.clear();
	}
	float get_leaf_flutter() const { return leaf_flutter; }
	void set_crown_occlusion(float p_amount) {
		crown_occlusion = CLAMP(p_amount, 0.0f, 2.0f);
		mesh_cache.clear();
	}
	float get_crown_occlusion() const { return crown_occlusion; }
	void set_veteran(float p_amount) {
		veteran = CLAMP(p_amount, 0.0f, 1.0f);
		mesh_cache.clear();
	}
	float get_veteran() const { return veteran; }
	void set_fire_scars(int p_count) {
		fire_scars = CLAMP(p_count, 0, 4);
		mesh_cache.clear();
	}
	int get_fire_scars() const { return fire_scars; }
	void set_kelo(bool p_kelo) {
		kelo = p_kelo;
		mesh_cache.clear();
	}
	bool get_kelo() const { return kelo; }
	int get_veteran_feature_count() const { return veteran_features.size(); }
	Array get_veteran_features() const;

	Ref<ArrayMesh> generate();

	// Placement (docs/ideas/trees.md, section 8): the preset's habitat as PlantSpecies rules,
	// a species with generated variants, and stands as Biomes for VegetationField3D.
	void apply_habitat(const Ref<PlantSpecies> &p_species) const;
	Ref<PlantSpecies> make_species(bool p_stand_grown, int p_variants);
	// Heath shrubs for vegetation's placement (trees.md 5u): meshes, footprint, canopy radius and
	// far colour, no climate or terrain rules.
	// How a species comes back after a fire kills its crown (trees.md 5ah; Pausas et al. 2004, Paula et al. 2009,
	// BROT): new shoots from buds under thick bark all along stem and limbs; a clump from the root crown; seedlings from
	// the seed bank or serotinous cones, the parent dead; or nothing.
	enum FireResponse {
		FIRE_NONE,
		FIRE_EPICORMIC,
		FIRE_BASAL,
		FIRE_SEEDER,
	};
	static FireResponse get_fire_response(Preset p_preset);
	void _fire_prune();
	void _fire_char(Builder &r_bark);
	void _grow_fire_regrowth(Builder &r_bark, Builder &r_leaves);

	enum ShrubForm {
		SHRUB_YOUNG,
		SHRUB_MATURE,
		SHRUB_OLD,
		SHRUB_THICKET,
		SHRUB_CUSHION,
		SHRUB_HEDGE,
		SHRUB_LAID_HEDGE,
		SHRUB_MAX,
	};
	static Ref<PlantSpecies> make_shrub_species(Preset p_preset, ShrubForm p_form, int p_variants, const Dictionary &p_season);
	// A species' living variants only: placed species carry their fire band variants after them (meta
	// tree_fire_band), so code that cycles meshes by index must use this.
	static TypedArray<Mesh> get_living_meshes(const Ref<PlantSpecies> &p_species);
	// Open share of a heath shrub's flowers on a day of the year (0 for other presets).
	static float get_bloom(Preset p_preset, float p_day_of_year);
	Ref<Biome> make_stand(Stand p_stand, int p_variants);
	Ref<Biome> _make_stand(Stand p_stand, int p_variants);
	Ref<Biome> _make_edge(Stand p_stand, int p_variants);
	// make_stand and make_edge called from outside a cached set keep their stand in the world cache (PlantGenerator's set stage).
	Ref<Biome> _stand_cached(const char *p_method, Stand p_stand, int p_variants, Ref<Biome> (TreeGenerator::*p_make)(Stand, int));
	Ref<Biome> make_woodland(int p_variants, Region p_region = REGION_EUROPE);
	Ref<Biome> make_succession(Stand p_stand, int p_variants);
	Ref<Biome> make_edge(Stand p_stand, int p_variants);
	void clear_cache();

	float get_height() const { return height; }
	float get_crown_radius() const { return crown_radius; }
	float get_crown_base() const { return crown_base; }
	float get_bole_height() const { return bole_height; }
	PackedFloat32Array get_foliage_profile(int p_bins) const;
	int get_internode_count() const;
	int get_dead_branch_count() const;
	int get_leaf_count() const { return leaf_count; }
	float get_leaf_area_index() const { return leaf_area_index; }
	int get_shed_count() const { return shed_count; }
	int get_collision_prune_count() const { return collision_prunes; }
	int get_collision_deflect_count() const { return collision_deflects; }
	int get_generation_usec() const { return int(generation_usec); }

	TreeGenerator();
	~TreeGenerator();
};

VARIANT_ENUM_CAST(TreeGenerator::Preset);
VARIANT_ENUM_CAST(TreeGenerator::Phyllotaxis);
VARIANT_ENUM_CAST(TreeGenerator::Param);
VARIANT_ENUM_CAST(TreeGenerator::Stand);
VARIANT_ENUM_CAST(TreeGenerator::Region);
VARIANT_ENUM_CAST(TreeGenerator::Climber);
VARIANT_ENUM_CAST(TreeGenerator::LeafKind);
VARIANT_ENUM_CAST(TreeGenerator::RigField);
VARIANT_ENUM_CAST(TreeGenerator::ShrubForm);
VARIANT_ENUM_CAST(TreeGenerator::FireResponse);
VARIANT_ENUM_CAST(TreeGenerator::SuccessionKind);
VARIANT_ENUM_CAST(TreeGenerator::BeaverCut);
VARIANT_ENUM_CAST(TreeGenerator::VariantKind);
