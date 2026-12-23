/**************************************************************************/
/*  color_transfer_grade.cpp                                              */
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

#include "color_transfer_grade.h"

#include "core/math/random_pcg.h"
#include "core/object/class_db.h"

// Colour space of Reinhard, Ashikhmin, Gooch and Shirley 2001 ("Color Transfer between Images", IEEE CG&A 21(5)):
// RGB to LMS (their eq. 4, the XYZ step folded in), log10, then l-alpha-beta (eq. 6), decorrelated for natural
// images (Ruderman et al. 1998). Inputs are the display's [0, 1] values taken as linear, as the paper does with
// its images and as the LUT is indexed.
Vector3 ColorTransferGrade::rgb_to_lab(const Vector3 &p_rgb) {
	Vector3 lms(0.3811f * p_rgb.x + 0.5783f * p_rgb.y + 0.0402f * p_rgb.z,
			0.1967f * p_rgb.x + 0.7244f * p_rgb.y + 0.0782f * p_rgb.z,
			0.0241f * p_rgb.x + 0.1288f * p_rgb.y + 0.8444f * p_rgb.z);
	const real_t inv_ln10 = 1.0 / Math::log(10.0);
	lms = Vector3(Math::log(MAX(lms.x, (real_t)1e-4)), Math::log(MAX(lms.y, (real_t)1e-4)), Math::log(MAX(lms.z, (real_t)1e-4))) * inv_ln10;
	return Vector3((lms.x + lms.y + lms.z) / Math::sqrt(3.0), (lms.x + lms.y - 2.0 * lms.z) / Math::sqrt(6.0), (lms.x - lms.y) / Math::sqrt(2.0));
}

Vector3 ColorTransferGrade::lab_to_rgb(const Vector3 &p_lab) {
	const real_t a = p_lab.x / Math::sqrt(3.0);
	const real_t b = p_lab.y / Math::sqrt(6.0);
	const real_t g = p_lab.z / Math::sqrt(2.0);
	const Vector3 lms(Math::pow((real_t)10.0, a + b + g), Math::pow((real_t)10.0, a + b - g), Math::pow((real_t)10.0, real_t(a - 2.0 * b)));
	return Vector3(4.4679f * lms.x - 3.5873f * lms.y + 0.1193f * lms.z,
			-1.2186f * lms.x + 2.3809f * lms.y - 0.1624f * lms.z,
			0.0497f * lms.x - 0.2439f * lms.y + 1.2045f * lms.z);
}

// Every pixel of the images, as [0, 1] RGB, thinned to about a million samples.
void ColorTransferGrade::_collect(const TypedArray<Image> &p_images, Vector<Vector3> &r_samples) {
	int64_t total = 0;
	for (int i = 0; i < p_images.size(); i++) {
		Ref<Image> img = p_images[i];
		if (img.is_valid() && !img->is_empty()) {
			total += int64_t(img->get_width()) * img->get_height();
		}
	}
	const int64_t stride = MAX<int64_t>(1, (total + 999999) / 1000000);
	int64_t n = 0;
	for (int i = 0; i < p_images.size(); i++) {
		Ref<Image> img = p_images[i];
		if (img.is_null() || img->is_empty()) {
			continue;
		}
		if (img->is_compressed()) {
			img = img->duplicate();
			img->decompress();
		}
		const int w = img->get_width();
		const int h = img->get_height();
		for (int y = 0; y < h; y++) {
			for (int x = 0; x < w; x++, n++) {
				if (n % stride == 0) {
					const Color c = img->get_pixel(x, y);
					r_samples.push_back(Vector3(CLAMP(c.r, 0.0f, 1.0f), CLAMP(c.g, 0.0f, 1.0f), CLAMP(c.b, 0.0f, 1.0f)));
				}
			}
		}
	}
}

// Reinhard et al.'s swatches (their section 4): the samples split at l = reinhard_split (log10 LMS) into a bright set
// (sky, lit cloud) and a dark set (foliage, ground), each with its mean and standard deviation per l-alpha-beta axis.
void ColorTransferGrade::_fit_reinhard(const Vector<Vector3> &p_source, const Vector<Vector3> &p_reference) {
	auto stats = [this](const Vector<Vector3> &p_samples, PackedVector3Array &r_means, PackedVector3Array &r_devs) {
		Vector3 sum[2];
		Vector3 sq[2];
		double count[2] = { 0.0, 0.0 };
		Vector3 all_sum;
		Vector3 all_sq;
		for (const Vector3 &c : p_samples) {
			const Vector3 q = rgb_to_lab(c);
			const int k = q.x >= reinhard_split ? 0 : 1;
			sum[k] += q;
			sq[k] += q * q;
			count[k] += 1.0;
			all_sum += q;
			all_sq += q * q;
		}
		r_means.resize(2);
		r_devs.resize(2);
		const double n_all = MAX(1.0, count[0] + count[1]);
		for (int k = 0; k < 2; k++) {
			// A set with too few samples to measure takes the whole image's statistics.
			const bool own = count[k] >= 64.0;
			const double n = own ? count[k] : n_all;
			const Vector3 m = (own ? sum[k] : all_sum) / n;
			const Vector3 v = (own ? sq[k] : all_sq) / n - m * m;
			r_means.write[k] = m;
			r_devs.write[k] = Vector3(Math::sqrt(MAX(v.x, (real_t)1e-8)), Math::sqrt(MAX(v.y, (real_t)1e-8)), Math::sqrt(MAX(v.z, (real_t)1e-8)));
		}
	};
	stats(p_source, source_means, source_deviations);
	stats(p_reference, reference_means, reference_deviations);
}

static float _quantile(const Vector<float> &p_sorted, float p_fraction) {
	const float pos = p_fraction * (p_sorted.size() - 1);
	const int i = MIN(int(pos), p_sorted.size() - 1);
	const int j = MIN(i + 1, p_sorted.size() - 1);
	return Math::lerp(p_sorted[i], p_sorted[j], pos - i);
}

// Piecewise-linear map through the quantile pairs, held at the ends (numpy's interp, as in the fitting script).
static float _remap(float p_v, const float *p_from, const float *p_to, int p_count) {
	if (p_v <= p_from[0]) {
		return p_to[0];
	}
	for (int i = 1; i < p_count; i++) {
		if (p_v <= p_from[i]) {
			const float span = p_from[i] - p_from[i - 1];
			return span > 1e-12f ? Math::lerp(p_to[i - 1], p_to[i], (p_v - p_from[i - 1]) / span) : p_to[i];
		}
	}
	return p_to[p_count - 1];
}

// Iterative distribution transfer (Pitie, Kokaram and Dahyot 2005, ICCV; CVIU 107, 2007): the source's RGB samples
// are matched to the reference's along the three axes of a random rotation, each by a 1D map between their quantiles,
// and again for each further rotation. Coarse maps (9 quantiles, 6 rotations) keep the method's colour fringes away
// (docs/ideas/color-transfer-grade.md); the rotations come from a fixed seed, so a fit repeats exactly.
void ColorTransferGrade::_fit_distribution(const Vector<Vector3> &p_source, const Vector<Vector3> &p_reference) {
	const int iters = distribution_iterations;
	const int nq = distribution_quantiles;
	distribution_rotations.resize(iters * 9);
	distribution_source_quantiles.resize(iters * 3 * nq);
	distribution_reference_quantiles.resize(iters * 3 * nq);
	Vector<Vector3> x = p_source;
	RandomPCG rng(1);
	Vector<float> xs;
	Vector<float> ys;
	xs.resize(x.size());
	ys.resize(p_reference.size());
	for (int it = 0; it < iters; it++) {
		// A random orthonormal basis (Gram-Schmidt on three normal vectors).
		Vector3 axis[3];
		for (int k = 0; k < 3; k++) {
			Vector3 v;
			do {
				const double draw_1 = rng.randfn(0.0, 1.0);
				const double draw_2 = rng.randfn(0.0, 1.0);
				const double draw_3 = rng.randfn(0.0, 1.0);
				v = Vector3(draw_3, draw_2, draw_1);
				for (int j = 0; j < k; j++) {
					v -= axis[j] * v.dot(axis[j]);
				}
			} while (v.length() < 1e-3);
			axis[k] = v.normalized();
		}
		Vector<Vector3> mapped;
		mapped.resize(x.size());
		for (int k = 0; k < 3; k++) {
			for (int c = 0; c < 3; c++) {
				distribution_rotations.write[it * 9 + k * 3 + c] = axis[k][c];
			}
			for (int i = 0; i < x.size(); i++) {
				xs.write[i] = x[i].dot(axis[k]);
			}
			for (int i = 0; i < p_reference.size(); i++) {
				ys.write[i] = p_reference[i].dot(axis[k]);
			}
			Vector<float> xs_sorted = xs;
			Vector<float> ys_sorted = ys;
			xs_sorted.sort();
			ys_sorted.sort();
			float *src_q = distribution_source_quantiles.ptrw() + (it * 3 + k) * nq;
			float *ref_q = distribution_reference_quantiles.ptrw() + (it * 3 + k) * nq;
			for (int q = 0; q < nq; q++) {
				src_q[q] = _quantile(xs_sorted, float(q) / (nq - 1));
				ref_q[q] = _quantile(ys_sorted, float(q) / (nq - 1));
			}
			for (int i = 0; i < x.size(); i++) {
				mapped.write[i] += axis[k] * _remap(xs[i], src_q, ref_q, nq);
			}
		}
		x = mapped;
	}
}

Error ColorTransferGrade::fit(const TypedArray<Image> &p_source_images, const TypedArray<Image> &p_reference_images) {
	Vector<Vector3> source;
	Vector<Vector3> reference;
	_collect(p_source_images, source);
	_collect(p_reference_images, reference);
	ERR_FAIL_COND_V_MSG(source.size() < 2 || reference.size() < 2, ERR_INVALID_PARAMETER, "ColorTransferGrade.fit() needs pixels in both the source and the reference images.");
	_fit_reinhard(source, reference);
	_fit_distribution(source, reference);
	_changed();
	return OK;
}

bool ColorTransferGrade::is_fitted() const {
	if (method == METHOD_REINHARD) {
		return source_means.size() == 2 && source_deviations.size() == 2 && reference_means.size() == 2 && reference_deviations.size() == 2;
	}
	const int n = distribution_iterations * 3 * distribution_quantiles;
	return distribution_iterations > 0 && distribution_rotations.size() == distribution_iterations * 9 && distribution_source_quantiles.size() == n && distribution_reference_quantiles.size() == n;
}

// Each colour takes each swatch's transfer (their eq. 10 to 11: shift by the mean, scale by the deviation ratio) by
// a Gaussian of its distance to that swatch, in the source swatch's standard deviations.
Vector3 ColorTransferGrade::_transfer_reinhard(const Vector3 &p_rgb) const {
	const Vector3 q = rgb_to_lab(p_rgb);
	Vector3 acc;
	real_t wsum = 0.0;
	for (int k = 0; k < 2; k++) {
		const Vector3 sm = source_means[k];
		const Vector3 ss = source_deviations[k];
		const Vector3 d = (q - sm) / ss;
		const real_t w = Math::exp(-0.5 * d.length_squared()) + 1e-12;
		acc += w * ((q - sm) * (reference_deviations[k] / ss) + reference_means[k]);
		wsum += w;
	}
	return lab_to_rgb(acc / wsum);
}

Vector3 ColorTransferGrade::_transfer_distribution(const Vector3 &p_rgb) const {
	const int nq = distribution_quantiles;
	Vector3 x = p_rgb;
	for (int it = 0; it < distribution_iterations; it++) {
		Vector3 out;
		for (int k = 0; k < 3; k++) {
			const float *r = distribution_rotations.ptr() + it * 9 + k * 3;
			const Vector3 axis(r[0], r[1], r[2]);
			const int at = (it * 3 + k) * nq;
			out += axis * _remap(x.dot(axis), distribution_source_quantiles.ptr() + at, distribution_reference_quantiles.ptr() + at, nq);
		}
		x = out;
	}
	return x;
}

Color ColorTransferGrade::transfer_color(const Color &p_color) const {
	if (!is_fitted()) {
		return p_color;
	}
	const Vector3 in(p_color.r, p_color.g, p_color.b);
	const Vector3 o = (method == METHOD_REINHARD ? _transfer_reinhard(in) : _transfer_distribution(in)).clampf(0.0, 1.0);
	return Color(o.x, o.y, o.z, p_color.a);
}

// The grade baked over the [0, 1] display cube for Environment.adjustment_color_correction (indexed by the tone-mapped
// sRGB values, as the fit's images were). Unfitted, it is the identity.
Ref<ImageTexture3D> ColorTransferGrade::get_lut() const {
	if (lut.is_valid() && !lut_dirty) {
		return lut;
	}
	const int n = lut_size;
	Vector<Ref<Image>> slices;
	for (int b = 0; b < n; b++) {
		Ref<Image> img = Image::create_empty(n, n, false, Image::FORMAT_RGBA8);
		for (int g = 0; g < n; g++) {
			for (int r = 0; r < n; r++) {
				const float inv = 1.0f / (n - 1);
				img->set_pixel(r, g, transfer_color(Color(r * inv, g * inv, b * inv)));
			}
		}
		slices.push_back(img);
	}
	if (lut.is_null()) {
		lut.instantiate();
	}
	lut->create(Image::FORMAT_RGBA8, n, n, n, false, slices);
	lut_dirty = false;
	return lut;
}

void ColorTransferGrade::_changed() {
	lut_dirty = true;
	emit_changed();
}

void ColorTransferGrade::set_method(Method p_method) {
	method = p_method;
	_changed();
}
ColorTransferGrade::Method ColorTransferGrade::get_method() const { return method; }
void ColorTransferGrade::set_lut_size(int p_size) {
	lut_size = CLAMP(p_size, 2, 65);
	_changed();
}
int ColorTransferGrade::get_lut_size() const { return lut_size; }
void ColorTransferGrade::set_reinhard_split(float p_split) {
	reinhard_split = p_split;
	_changed();
}
float ColorTransferGrade::get_reinhard_split() const { return reinhard_split; }
void ColorTransferGrade::set_source_means(const PackedVector3Array &p_v) {
	source_means = p_v;
	_changed();
}
PackedVector3Array ColorTransferGrade::get_source_means() const { return source_means; }
void ColorTransferGrade::set_source_deviations(const PackedVector3Array &p_v) {
	source_deviations = p_v;
	_changed();
}
PackedVector3Array ColorTransferGrade::get_source_deviations() const { return source_deviations; }
void ColorTransferGrade::set_reference_means(const PackedVector3Array &p_v) {
	reference_means = p_v;
	_changed();
}
PackedVector3Array ColorTransferGrade::get_reference_means() const { return reference_means; }
void ColorTransferGrade::set_reference_deviations(const PackedVector3Array &p_v) {
	reference_deviations = p_v;
	_changed();
}
PackedVector3Array ColorTransferGrade::get_reference_deviations() const { return reference_deviations; }
void ColorTransferGrade::set_distribution_iterations(int p_iterations) {
	distribution_iterations = MAX(p_iterations, 0);
	_changed();
}
int ColorTransferGrade::get_distribution_iterations() const { return distribution_iterations; }
void ColorTransferGrade::set_distribution_quantiles(int p_quantiles) {
	distribution_quantiles = MAX(p_quantiles, 2);
	_changed();
}
int ColorTransferGrade::get_distribution_quantiles() const { return distribution_quantiles; }
void ColorTransferGrade::set_distribution_rotations(const PackedFloat32Array &p_v) {
	distribution_rotations = p_v;
	_changed();
}
PackedFloat32Array ColorTransferGrade::get_distribution_rotations() const { return distribution_rotations; }
void ColorTransferGrade::set_distribution_source_quantiles(const PackedFloat32Array &p_v) {
	distribution_source_quantiles = p_v;
	_changed();
}
PackedFloat32Array ColorTransferGrade::get_distribution_source_quantiles() const { return distribution_source_quantiles; }
void ColorTransferGrade::set_distribution_reference_quantiles(const PackedFloat32Array &p_v) {
	distribution_reference_quantiles = p_v;
	_changed();
}
PackedFloat32Array ColorTransferGrade::get_distribution_reference_quantiles() const { return distribution_reference_quantiles; }

void ColorTransferGrade::_bind_methods() {
	ClassDB::bind_static_method("ColorTransferGrade", D_METHOD("rgb_to_lab", "rgb"), &ColorTransferGrade::rgb_to_lab);
	ClassDB::bind_static_method("ColorTransferGrade", D_METHOD("lab_to_rgb", "lab"), &ColorTransferGrade::lab_to_rgb);
	ClassDB::bind_method(D_METHOD("fit", "source_images", "reference_images"), &ColorTransferGrade::fit);
	ClassDB::bind_method(D_METHOD("is_fitted"), &ColorTransferGrade::is_fitted);
	ClassDB::bind_method(D_METHOD("transfer_color", "color"), &ColorTransferGrade::transfer_color);
	ClassDB::bind_method(D_METHOD("get_lut"), &ColorTransferGrade::get_lut);

	ClassDB::bind_method(D_METHOD("set_method", "method"), &ColorTransferGrade::set_method);
	ClassDB::bind_method(D_METHOD("get_method"), &ColorTransferGrade::get_method);
	ClassDB::bind_method(D_METHOD("set_lut_size", "size"), &ColorTransferGrade::set_lut_size);
	ClassDB::bind_method(D_METHOD("get_lut_size"), &ColorTransferGrade::get_lut_size);
	ClassDB::bind_method(D_METHOD("set_reinhard_split", "split"), &ColorTransferGrade::set_reinhard_split);
	ClassDB::bind_method(D_METHOD("get_reinhard_split"), &ColorTransferGrade::get_reinhard_split);
	ClassDB::bind_method(D_METHOD("set_source_means", "means"), &ColorTransferGrade::set_source_means);
	ClassDB::bind_method(D_METHOD("get_source_means"), &ColorTransferGrade::get_source_means);
	ClassDB::bind_method(D_METHOD("set_source_deviations", "deviations"), &ColorTransferGrade::set_source_deviations);
	ClassDB::bind_method(D_METHOD("get_source_deviations"), &ColorTransferGrade::get_source_deviations);
	ClassDB::bind_method(D_METHOD("set_reference_means", "means"), &ColorTransferGrade::set_reference_means);
	ClassDB::bind_method(D_METHOD("get_reference_means"), &ColorTransferGrade::get_reference_means);
	ClassDB::bind_method(D_METHOD("set_reference_deviations", "deviations"), &ColorTransferGrade::set_reference_deviations);
	ClassDB::bind_method(D_METHOD("get_reference_deviations"), &ColorTransferGrade::get_reference_deviations);
	ClassDB::bind_method(D_METHOD("set_distribution_iterations", "iterations"), &ColorTransferGrade::set_distribution_iterations);
	ClassDB::bind_method(D_METHOD("get_distribution_iterations"), &ColorTransferGrade::get_distribution_iterations);
	ClassDB::bind_method(D_METHOD("set_distribution_quantiles", "quantiles"), &ColorTransferGrade::set_distribution_quantiles);
	ClassDB::bind_method(D_METHOD("get_distribution_quantiles"), &ColorTransferGrade::get_distribution_quantiles);
	ClassDB::bind_method(D_METHOD("set_distribution_rotations", "rotations"), &ColorTransferGrade::set_distribution_rotations);
	ClassDB::bind_method(D_METHOD("get_distribution_rotations"), &ColorTransferGrade::get_distribution_rotations);
	ClassDB::bind_method(D_METHOD("set_distribution_source_quantiles", "quantiles"), &ColorTransferGrade::set_distribution_source_quantiles);
	ClassDB::bind_method(D_METHOD("get_distribution_source_quantiles"), &ColorTransferGrade::get_distribution_source_quantiles);
	ClassDB::bind_method(D_METHOD("set_distribution_reference_quantiles", "quantiles"), &ColorTransferGrade::set_distribution_reference_quantiles);
	ClassDB::bind_method(D_METHOD("get_distribution_reference_quantiles"), &ColorTransferGrade::get_distribution_reference_quantiles);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "method", PROPERTY_HINT_ENUM, "Reinhard,Distribution"), "set_method", "get_method");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "lut_size", PROPERTY_HINT_RANGE, "2,65,1"), "set_lut_size", "get_lut_size");
	ADD_GROUP("Reinhard", "");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "reinhard_split", PROPERTY_HINT_RANGE, "-4,0,0.01"), "set_reinhard_split", "get_reinhard_split");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_VECTOR3_ARRAY, "source_means"), "set_source_means", "get_source_means");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_VECTOR3_ARRAY, "source_deviations"), "set_source_deviations", "get_source_deviations");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_VECTOR3_ARRAY, "reference_means"), "set_reference_means", "get_reference_means");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_VECTOR3_ARRAY, "reference_deviations"), "set_reference_deviations", "get_reference_deviations");
	ADD_GROUP("Distribution", "distribution_");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "distribution_iterations", PROPERTY_HINT_RANGE, "0,32,1"), "set_distribution_iterations", "get_distribution_iterations");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "distribution_quantiles", PROPERTY_HINT_RANGE, "2,129,1"), "set_distribution_quantiles", "get_distribution_quantiles");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_FLOAT32_ARRAY, "distribution_rotations"), "set_distribution_rotations", "get_distribution_rotations");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_FLOAT32_ARRAY, "distribution_source_quantiles"), "set_distribution_source_quantiles", "get_distribution_source_quantiles");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_FLOAT32_ARRAY, "distribution_reference_quantiles"), "set_distribution_reference_quantiles", "get_distribution_reference_quantiles");

	BIND_ENUM_CONSTANT(METHOD_REINHARD);
	BIND_ENUM_CONSTANT(METHOD_DISTRIBUTION);
}
