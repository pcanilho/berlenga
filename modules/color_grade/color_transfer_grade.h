/**************************************************************************/
/*  color_transfer_grade.h                                                */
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

#include "core/io/image.h"
#include "core/io/resource.h"
#include "scene/resources/image_texture.h"

// A camera grade measured from reference images: the shot's colour distribution moved to the reference's, baked
// into a 3D LUT for Environment.adjustment_color_correction. Two published methods: Reinhard et al. 2001 (two swatches)
// and Pitie et al. 2005 (iterative distribution transfer). docs/ideas/color-transfer-grade.md.
class ColorTransferGrade : public Resource {
	GDCLASS(ColorTransferGrade, Resource);

public:
	enum Method {
		METHOD_REINHARD,
		METHOD_DISTRIBUTION,
	};

private:
	Method method = METHOD_DISTRIBUTION;
	int lut_size = 33;

	float reinhard_split = -1.2f;
	PackedVector3Array source_means;
	PackedVector3Array source_deviations;
	PackedVector3Array reference_means;
	PackedVector3Array reference_deviations;

	int distribution_iterations = 6;
	int distribution_quantiles = 9;
	PackedFloat32Array distribution_rotations;
	PackedFloat32Array distribution_source_quantiles;
	PackedFloat32Array distribution_reference_quantiles;

	mutable Ref<ImageTexture3D> lut;
	mutable bool lut_dirty = true;

	void _changed();
	static void _collect(const TypedArray<Image> &p_images, Vector<Vector3> &r_samples);
	void _fit_reinhard(const Vector<Vector3> &p_source, const Vector<Vector3> &p_reference);
	void _fit_distribution(const Vector<Vector3> &p_source, const Vector<Vector3> &p_reference);
	Vector3 _transfer_reinhard(const Vector3 &p_rgb) const;
	Vector3 _transfer_distribution(const Vector3 &p_rgb) const;

protected:
	static void _bind_methods();

public:
	static Vector3 rgb_to_lab(const Vector3 &p_rgb);
	static Vector3 lab_to_rgb(const Vector3 &p_lab);

	Error fit(const TypedArray<Image> &p_source_images, const TypedArray<Image> &p_reference_images);
	bool is_fitted() const;
	Color transfer_color(const Color &p_color) const;
	Ref<ImageTexture3D> get_lut() const;

	void set_method(Method p_method);
	Method get_method() const;
	void set_lut_size(int p_size);
	int get_lut_size() const;

	void set_reinhard_split(float p_split);
	float get_reinhard_split() const;
	void set_source_means(const PackedVector3Array &p_v);
	PackedVector3Array get_source_means() const;
	void set_source_deviations(const PackedVector3Array &p_v);
	PackedVector3Array get_source_deviations() const;
	void set_reference_means(const PackedVector3Array &p_v);
	PackedVector3Array get_reference_means() const;
	void set_reference_deviations(const PackedVector3Array &p_v);
	PackedVector3Array get_reference_deviations() const;

	void set_distribution_iterations(int p_iterations);
	int get_distribution_iterations() const;
	void set_distribution_quantiles(int p_quantiles);
	int get_distribution_quantiles() const;
	void set_distribution_rotations(const PackedFloat32Array &p_v);
	PackedFloat32Array get_distribution_rotations() const;
	void set_distribution_source_quantiles(const PackedFloat32Array &p_v);
	PackedFloat32Array get_distribution_source_quantiles() const;
	void set_distribution_reference_quantiles(const PackedFloat32Array &p_v);
	PackedFloat32Array get_distribution_reference_quantiles() const;
};

VARIANT_ENUM_CAST(ColorTransferGrade::Method);
