# Shadow levels for far trees and near shrubs

The sun's near cascades drew the far meshes of trees and shrubs, and the near shrubs' leaves and buds, at full detail.
They now carry shadow-only levels, as near trees' wood does ([tree-shadow-levels.md](tree-shadow-levels.md)): simpler wood, and leaves that keep their place and
area in a quarter of the triangles.

## Problem

Bamboo meadow (grass bench, `--bamboo-shot --weather`, wind 7 m/s, 1280x720, one map per cascade), GPU-culled shadow
triangles: 33 to 36 M, 28 to 31 M, 28 to 32 M and 7.4 M in the four cascades. Caching saves none of it: each plant sways 0.3 to
0.8 m, and the finest cascade's texel is 1.5 cm, the coarsest's 15 cm, so every plant is redrawn whenever its cascade is.

Counted by mesh:

- Far meshes of the bamboo understory's shrubs (tea, loropetalum, camellia, azalea) and of edge trees: the wood's chain
  went from 190 thousand triangles straight to 15 thousand at 5 cm. Every cascade with a texel under 5 cm drew the 190.
- The same meshes' instanced shoots: 8 triangles a leaf at every level.
- The near shrubs' wood: 259 thousand, 219 thousand at 5.4 mm, then 15 thousand at 5 cm.
- The near shrubs' instanced shoots, 8 triangles a leaf (about 40% of the two nearest cascades once the far meshes were
  down), and their buds: 28 triangles for 6 mm by 2 mm, 104 thousand on a tea shrub, all or nothing at 5 cm.

## Sources

- Fortnite Chapter 4's virtual shadow maps (Epic tech blog, 2023): trees cast through proxies of about 60 thousand
  triangles, against 300 thousand and more for the visible tree.
- Unreal 5.8 documentation, Virtual Shadow Maps: a mesh with world position offset always invalidates its cached pages; the
  advice is to disable the offset by distance and use LODs. Nothing newer on swaying foliage in cached shadows in the
  SIGGRAPH 2026 Advances course.
- Cook, Halstead, Planck and Ryu, "Stochastic Simplification of Aggregate Detail", SIGGRAPH 2007: keep the covered
  area. Here no leaf is dropped: dropping them moved the dappled pattern (tree-shadow-levels.md, 14 Dec).

## Design

- **Wood.** `_bark_lods` gives every far mesh the trees' two shadow-only levels (1.2 and 2.5 cm), within a quarter of the
  level's error; twigs under 1 cm lose rings along their axis within all of it.
- **Near shrubs' wood.** The same two errors as levels of the camera's own chain, between 5.4 mm and 5 cm.
- **Far shoots' leaves.** Each shoot mesh gets a shadow mesh. A leaf's lens of 8 triangles becomes its flat outline (4) at
  1.2 cm and a diamond of the outline's area (2) from 2.5 cm on. A scanned card becomes its flat rectangle. The camera and
  the path tracer keep their own leaves. Near shoots do the same, and their twigs lose the middle ring where it fits.
- **Buds and other small slender crown parts.** Where a piece is no longer than the level's error: two crossed diamonds
  through its own vertices (4 triangles). A convex body's mean projected area is a quarter of its surface (Cauchy) and a
  flat face's half its area; a piece whose diamonds cover less than four fifths of that, such as a berry, stays whole.

## Results

Lavapipe, 23 Dec, the same frames of the same bench before and after (GPU-culled triangles, millions). The third and
fourth cascades also gain from the masks of [shadow-receiver-cull-fog.md](shadow-receiver-cull-fog.md), 23 Dec.

| Cascade | Before | Far levels and masks | With the near levels |
|---|---|---|---|
| 1 | 33.8 | 26.3 | 18.7 |
| 2 | 29.1 | 22.8 | 15.1 |
| 3 | 28.6 | 13.1 | 10.7 |
| 4 | 7.3 | 3.3 | 3.1 |
| Sum | 98.8 | 65.5 | 47.6 |

Meadow still (no wind) against the same frame with 16384 px 32-bit shadow maps: 35.5 dB before, 35.5 dB with the far levels and masks,
35.5 dB with the near levels too; mean error 0.836/255 before, 0.839/255 after. Before against after: 53.8 dB, 0.08% of
pixels over 8/255, the worst tile not told apart by eye.

## Near trees: the camera's levels

A near tree's mesh drew every triangle until its 5 cm level, 47 m away at 1080p (error x 935 / distance under a pixel, 60
degrees): an oak 4.9 million triangles of leaves, 1.8 of wood and 1.0 of buds.

What others do, looked up 23 Dec 2026: NVIDIA's dynamic foliage (HPG 2026, "Real-time Path Tracing of Massive Dynamic
Foliage") and Nanite (Preserve Area, foliage voxels) simplify within a pixel and hold the area; Cook et al. (2007) thin
aggregates only where the pieces are at a pixel. So no leaf is dropped before 5 cm:

- **Leaves.** A leaf can be drawn from its own blade, its flat copy or its simple twin, each whole, without midribs (half
  the triangles) or as a diamond of the same area. The error of each is measured: the farthest any corner of one drawing
  lies from the other's surface, on 48 leaves of the tree, the 90th percentile (so
  one leaf in ten may move a little more than its level says). Each error takes the cheapest drawing
  within it. A level is made where it saves a third or more, lies 1.5 times farther out than the one before, and leaves
  out a triangle for every two vertices it adds. Without the last a rowan's leaflets as diamonds doubled its vertices
  (57 to 112 MB). A level that drops leaves takes another drawing only if it has no more vertices than the leaf's twin.
- **Wood.** 5.4 mm and the two errors of the shadow levels (1.2 and 2.5 cm), its relief and every twig kept. A shrub's
  first level (5.4 mm) is simplified the same way: a camellia's wood 327 to 188 thousand triangles, an azalea's 73 to 34. The sun's shadows take
  the same levels, so a near tree has no shadow-only ones.
- **Buds.** The two crossed diamonds above, where a bud is no longer than the level's error.
- **Path tracing** draws the full mesh, as before. Its positions move by less than 0.4 mm, the rounding of 16-bit
  positions in a slightly larger box.

| Leaves, thousand triangles | Full | First level | Second level | 5 cm |
|---|---|---|---|---|
| Oak | 4,902 | 2,451 at 5.8 mm | 189 at 11.4 mm | 94 |
| Beech | 1,526 | 763 at 3.4 mm | 381 at 7.8 mm | 191 |
| Birch | 1,251 | 626 at 2.2 mm | 313 at 5.1 mm | 156 |

Four trees of a species at 7, 13, 26 and 44 m, 1080p, lavapipe, million triangles drawn:

| Species | Camera | Sun shadows | Pixels over 8/255 | Largest change of the mean colour |
|---|---|---|---|---|
| Oak | 31.1 to 15.3 | 31.6 to 5.9 | 9.3% | 0.2 |
| Beech | 20.5 to 12.9 | 14.6 to 8.9 | 4.6% | 0.1 |
| Birch | 12.6 to 6.8 | 8.2 to 4.4 | 3.2% | 0.1 |
| Rowan | 11.4 to 7.1 | 11.1 to 6.7 | 1.5% | 0.1 |
| Scots pine | 10.2 to 9.9 | 9.6 to 9.7 | 0.3% | 0.1 |

The pixels that differ are leaf edges a pixel wide; at a 100% crop the trees are the same. A pine's needles are sprays of
two triangles, which have nothing to leave out before thinning. No GPU time is measured yet.

The grass bench's meadow still (`--bamboo-shot`, 2560x1440, summer), GPU-culled plant triangles with the same plants loaded:
camera 9.54 to 7.47 million, sun cascades 2 and 3 33.0 to 29.5, 4 and 5 36.3 to 32.6.

Memory of the leaves' vertices, before and after: oak 112 and 111 MB, rowan 57 and 57, beech 75 and 74, hawthorn 187 and
188. Their index buffers grow: oak 10 to 34 MB, rowan 2 to 17, hawthorn 44 to 62.
