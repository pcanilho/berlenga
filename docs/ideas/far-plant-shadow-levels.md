# Shadow levels for far trees and shrubs

The sun's near cascades drew the far meshes of trees and shrubs at full detail. They now carry shadow-only levels, as
near trees do ([tree-shadow-levels.md](tree-shadow-levels.md)): simpler wood, and leaves that keep their place and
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
  the path tracer keep their own leaves.

## Results

RESULTS_HERE
