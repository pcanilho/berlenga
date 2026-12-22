#!/usr/bin/env python3
# Measured water types reduced to the water shaders' three channels (docs/ideas/water-types.md).
#
# Each water type is an absorption and a scattering spectrum (per metre). They are reduced to linear sRGB as
# docs/ideas/water-parameters.md ("How spectra become RGB") does: CIE 1931 colour matching functions (Wyman, Sloan
# and Shirley 2013 multi-lobe fit) under a 6504 K blackbody, to linear sRGB, then
# sigma_c = -ln(sum T w_c / sum w_c) / L over a path L = 2 m.
#
# Output: the C++ table for modules/godot_physx/water/water_types.h and a check table (photopic beam attenuation,
# black-disc sighting range 4.8 / c(550): Davies-Colley 1988, Zaneveld and Pegau 2003).
#
# Run: python3 -I tools/water/water_types.py [--check]

import csv
import math
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
PATH_M = 2.0
WL = list(range(380, 726, 5))


def _rows(name):
	with open(os.path.join(HERE, "data", name)) as f:
		return list(csv.DictReader(line for line in f if not line.startswith("#")))


def _interp(xs, ys, x):
	if x <= xs[0]:
		return ys[0]
	if x >= xs[-1]:
		return ys[-1]
	for i in range(1, len(xs)):
		if x <= xs[i]:
			t = (x - xs[i - 1]) / (xs[i] - xs[i - 1])
			return ys[i - 1] + t * (ys[i] - ys[i - 1])
	return ys[-1]


_pf = _rows("pope1997_aw.csv")
_pf_x = [float(r["wavelength_nm"]) for r in _pf]
_pf_y = [float(r["aw_per_m"]) for r in _pf]


def pure_water_a(l):
	return _interp(_pf_x, _pf_y, l)


def pure_water_b(l, sea=False):
	# Morel (1974): pure sea water b(500) = 0.00288 per m, fresh water 0.77 of it, lambda^-4.32.
	b500 = 0.00288 if sea else 0.00288 * 0.77
	return b500 * (500.0 / l) ** 4.32


def _g(x, mu, s1, s2):
	s = s1 if x < mu else s2
	return math.exp(-0.5 * ((x - mu) / s) ** 2)


def cmf(l):
	x = 1.056 * _g(l, 599.8, 37.9, 31.0) + 0.362 * _g(l, 442.0, 16.0, 26.7) - 0.065 * _g(l, 501.1, 20.4, 26.2)
	y = 0.821 * _g(l, 568.8, 46.9, 40.5) + 0.286 * _g(l, 530.9, 16.3, 31.1)
	z = 1.217 * _g(l, 437.0, 11.8, 36.0) + 0.681 * _g(l, 459.0, 26.0, 13.8)
	return x, y, z


def blackbody(l, t=6504.0):
	lm = l * 1e-9
	return 1.0 / (lm**5 * (math.exp(1.4388e-2 / (lm * t)) - 1.0))


def weights():
	# Linear sRGB channel responses (IEC 61966-2-1 XYZ to RGB) and photopic y, under the blackbody.
	w = []
	for l in WL:
		x, y, z = cmf(l)
		e = blackbody(l)
		r = 3.2406 * x - 1.5372 * y - 0.4986 * z
		g = -0.9689 * x + 1.8758 * y + 0.0415 * z
		b = 0.0557 * x - 0.2040 * y + 1.0570 * z
		# Negative lobes clipped: a channel only counts the wavelengths it responds to.
		w.append((max(r, 0.0) * e, max(g, 0.0) * e, max(b, 0.0) * e, y * e))
	return w


W = weights()


def reduce(spectrum, path=PATH_M):
	out = []
	for c in range(4):
		num = sum(math.exp(-spectrum[i] * path) * W[i][c] for i in range(len(WL)))
		den = sum(W[i][c] for i in range(len(WL)))
		out.append(-math.log(max(num / den, 1e-30)) / path)
	return out  # r, g, b, photopic


def cdom(a440, s):
	return [a440 * math.exp(-s * (l - 440.0)) for l in WL]


# Mineral particles as the engine's suspended load (water_sediment.h, per kg/m3), so the same silt looks alike in a
# preset and in the WorldWater sediment field: added in RGB, not spectrally.
MINERAL_A = (6.0, 12.0, 32.0)
MINERAL_B = (200.0, 200.0, 200.0)


def jerlov(t):
	rows = [r for r in _rows("williamson2022_jerlov_iop.csv") if r["water_type"] == t]
	xs = [float(r["wavelength_nm"]) for r in rows]
	a = [_interp(xs, [float(r["a_per_m"]) for r in rows], l) for l in WL]
	b = [_interp(xs, [float(r["b_per_m"]) for r in rows], l) for l in WL]
	return a, b


def sighting(c_spectrum):
	# Black-disc sighting range y = 4.8 / c (Davies-Colley 1988; Zaneveld and Pegau 2003), with c the beam
	# attenuation in the green, 550 nm, as a green-filter transmissometer reads it: optically pure water gives about
	# 80 m, as measured in the laboratory (Gall et al. 2013).
	return 4.8 / max(_interp(WL, c_spectrum, 550.0), 1e-6)


def inland_spectra(a440, s, tss_kg_m3, extra_b=0.0):
	# Mineral load flat at its green coefficient in the spectra (for the sighting check only).
	a = [pure_water_a(l) + c + MINERAL_A[1] * tss_kg_m3 for l, c in zip(WL, cdom(a440, s))]
	b = [pure_water_b(l) + extra_b + MINERAL_B[1] * tss_kg_m3 for l in WL]
	return a, b


def inland(a440, s, tss_kg_m3, extra_b=0.0):
	a = [pure_water_a(l) + c for l, c in zip(WL, cdom(a440, s))]
	b = [pure_water_b(l) + extra_b for l in WL]
	ar, br = reduce(a), reduce(b)
	for c in range(3):
		ar[c] += MINERAL_A[c] * tss_kg_m3
		br[c] += MINERAL_B[c] * tss_kg_m3
	sa, sb = inland_spectra(a440, s, tss_kg_m3, extra_b)
	return ar[:3], br[:3], sighting([x + y for x, y in zip(sa, sb)])


def clear_spring():
	# Blue Lake (Nelson Lakes, NZ): black-disc sighting range 70 to 80 m, against about 80 m for optically pure water
	# (Gall, Davies-Colley and Merrilees 2013, L&O 58:443). Take 75 m: what pure water lacks of that attenuation goes
	# half to a trace of humic matter (slope 0.015) and half to fine particles (flat scattering).
	pure = sighting([pure_water_a(l) + pure_water_b(l) for l in WL])
	extra = max(4.8 / 75.0 - 4.8 / pure, 0.0)
	b_extra = 0.5 * extra
	lo, hi = 0.0, 1.0
	for _ in range(50):
		mid = 0.5 * (lo + hi)
		y = sighting([pure_water_a(l) + c + pure_water_b(l) + b_extra for l, c in zip(WL, cdom(mid, 0.015))])
		if y > 75.0:
			lo = mid
		else:
			hi = mid
	return inland(lo, 0.015, 0.0, b_extra), lo, pure


TYPES = []


def build():
	g_sea = 0.90  # Petzold average particle, with pure water's share (water-parameters.md)
	for key, t, label, src in [
		("OPEN_OCEAN", "IB", "Open ocean", "Jerlov IB"),
		("OCEAN", "II", "Ocean", "Jerlov II"),
		("OCEAN_PRODUCTIVE", "III", "Productive ocean", "Jerlov III"),
		("COASTAL_CLEAR", "1C", "Clear coastal", "Jerlov 1C"),
		("COASTAL", "3C", "Coastal", "Jerlov 3C"),
		("COASTAL_TURBID", "5C", "Turbid coastal", "Jerlov 5C"),
	]:
		a, b = jerlov(t)
		TYPES.append((key, label, reduce(a)[:3], reduce(b)[:3], g_sea, sighting([x + y for x, y in zip(a, b)]), src + ", Williamson and Hollins 2022"))
	(ar, br, y), a440, pure = clear_spring()
	TYPES.append(("CLEAR_SPRING", "Clear spring", ar, br, g_sea, y, "Blue Lake NZ, Gall et al. 2013: a_CDOM(440) %.3f; pure water %.0f m" % (a440, pure)))
	# Rio Negro main stem: a_CDOM(440) mean 8.97 per m, slope about 0.015, suspended solids about 5 mg/L
	# (Remote Sensing 16:613, 2024, in situ).
	ar, br, y = inland(8.97, 0.015, 0.005)
	TYPES.append(("TANNIN_RIVER", "Tannin river", ar, br, g_sea, y, "Rio Negro main stem, Remote Sensing 16:613 (2024)"))
	# The darkest blackwater tributary in the same survey (Curicuriari, a_CDOM(440) 18.8 per m), the same load.
	ar, br, y = inland(18.8, 0.015, 0.005)
	TYPES.append(("BLACKWATER_SWAMP", "Blackwater swamp", ar, br, g_sea, y, "Curicuriari blackwater, Remote Sensing 16:613 (2024)"))


def main():
	build()
	check = "--check" in sys.argv
	pa = reduce([pure_water_a(l) for l in WL])
	pb = reduce([pure_water_b(l) for l in WL])
	print("// pure water floor: a %.4f %.4f %.4f  b %.4f %.4f %.4f" % (pa[0], pa[1], pa[2], pb[0], pb[1], pb[2]))
	for key, label, a, b, g, y, src in TYPES:
		if check:
			print("%-18s a %.4f %.4f %.4f  b %.4f %.4f %.4f  sighting %.2f m  (%s)" % (key, a[0], a[1], a[2], b[0], b[1], b[2], y, src))
		else:
			print('\t{ "%s", Vector3(%.4ff, %.4ff, %.4ff), Vector3(%.4ff, %.4ff, %.4ff), %.2ff, %.2ff }, // %s' % (label, a[0], a[1], a[2], b[0], b[1], b[2], g, y, src))


if __name__ == "__main__":
	main()
