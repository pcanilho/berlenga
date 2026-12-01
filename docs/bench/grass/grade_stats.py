# The bamboo shot's grade statistics (main.gd, GRADE_*): mean and standard deviation of each l-alpha-beta channel
# (Reinhard et al. 2001, "Color Transfer between Images"), per swatch (section 4), over the reference clip's frames and the shot's ungraded
# frames. Usage: python3 grade_stats.py REF_DIR SHOT.png [SHOT2.png ...]  (REF_DIR holds r0001.png .. r0751.png)
import glob
import sys

import numpy as np
from PIL import Image

M = np.array([[0.3811, 0.5783, 0.0402], [0.1967, 0.7244, 0.0782], [0.0241, 0.1288, 0.8444]])
A = np.diag([1 / np.sqrt(3), 1 / np.sqrt(6), 1 / np.sqrt(2)]) @ np.array([[1, 1, 1], [1, 1, -2], [1, -1, 0]])


def lab(path):
	a = np.asarray(Image.open(path).convert("RGB").resize((324, 576)), dtype=np.float64) / 255.0
	return np.log10(np.maximum(a.reshape(-1, 3) @ M.T, 1e-4)) @ A.T


SPLIT = -1.2  # main.gd GRADE_SPLIT: the bright (sky) and dark (foliage) swatches


def swatches(x):
	out = []
	for part in (x[x[:, 0] > SPLIT], x[x[:, 0] <= SPLIT]):
		out.append((part.mean(0), part.std(0)))
	return out


def vec(v):
	return "Vector3(%.4f, %.4f, %.4f)" % tuple(v)


ref = np.concatenate([lab(p) for p in sorted(glob.glob(sys.argv[1] + "/r0*.png"))[::50]])
src = np.concatenate([lab(p) for p in sys.argv[2:]])
for name, x in (("SRC", src), ("REF", ref)):
	sw = swatches(x)
	print("const GRADE_%s_MEAN := [%s, %s]" % (name, vec(sw[0][0]), vec(sw[1][0])))
	print("const GRADE_%s_STD := [%s, %s]" % (name, vec(sw[0][1]), vec(sw[1][1])))
