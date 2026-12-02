# Colour-transfer grade

A camera grade measured from a reference image or clip: the shot's colour distribution is moved to the
reference's and baked into a 3D LUT for `Environment.adjustment_color_correction`. The light underneath
stays physical; only the camera's grade changes. Today it is built in bench script
(`docs/bench/grass/main.gd`, `_reference_grade()`, constants `GRADE_*`); it should become an engine
resource (`ColorTransferGrade`: reference statistics in, LUT out).

## Methods tried

**Reinhard, Ashikhmin, Gooch and Shirley 2001**, "Color Transfer between Images", IEEE CG&A 21(5).
Per-channel mean and standard deviation in l-alpha-beta (log LMS, decorrelated), with two swatches as
the paper's section 4: frames split at l = -1.2 into a bright set (sky, lit cloud) and a dark set
(foliage, sward). Each colour takes each set's transfer by a Gaussian of its distance to that set.
In use in the bamboo shot. Weakness: it scales every chroma deviation by the reference/source spread
ratio, so outlier colours blow up. In one test framing, sunlit shrub leaves turned neon green, covering
15% of the left of the frame.

**Iterative distribution transfer, Pitié, Kokaram and Dahyot 2005** ("N-dimensional probability density
function transfer and its application to colour transfer", ICCV; CVIU 107, 2007). The RGB distribution
is matched along random 3D rotations in turn, each axis by a 1D quantile map. Prototyped offline:
- With 9 quantiles and 6 iterations, the neon dropped from 15% to 1.5%. Band means were close to the
  reference's, and no colour fringes appeared.
- With 65 quantiles, the method's known colour fringes showed along cloud edges. Coarse maps avoid them;
  the paper's regrain step is the full fix, but it is a post-process and can't be baked into a LUT.
- Baked into a 33^3 LUT, the result matched the direct mapping within 1/255 (mean absolute error).
- As GDScript constants it is 6 bases plus 2 x 6 x 3 x 9 floats. GDScript constants must be plain arrays
  (`PackedFloat32Array(...)` is not a constant expression).

Both need the shot's own ungraded statistics (render with `GRASS_DIAG=nograde`), and both must be
re-fitted when the shot's light or framing changes.

## Scripts (python3, numpy, Pillow)
- `color-transfer-grade/reinhard_stats.py <clip dir> <ungraded frame>`: the two-swatch statistics
  (the `GRADE_*` constants).
- `color-transfer-grade/reinhard_sim.py <ungraded> <reference> <out>`: applies the two-swatch transfer
  offline and reports the share of neon pixels and the band means.
- `color-transfer-grade/idt_fit.py <clip dir> <ungraded frame...>`: fits the IDT and prints GDScript
  constants.

Reference frames: every 50th frame of the clip (16 frames), at 324 x 576, with sRGB in [0, 1] treated
as linear, as Reinhard et al. do.
