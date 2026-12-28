/**************************************************************************/
/*  physx_export_plugin.cpp                                               */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#include "physx_export_plugin.h"

#include "physx_license.gen.h"

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/object/class_db.h"
#include "core/version.h"
#include "editor/export/editor_export_platform.h"
#include "editor/file_system/editor_paths.h"

namespace {

struct ModuleLibrary {
	const char *windows;
	const char *linuxbsd;
	// What the game loses without it -- shown in the export warning.
	const char *missing;
};

} //namespace

void PhysXExportPlugin::set_module_classes(const LocalVector<StringName> &p_before) {
	LocalVector<StringName> now;
	ClassDB::get_class_list(now);
	module_classes.clear();
	for (const StringName &name : now) {
		module_classes.insert(name);
	}
	for (const StringName &name : p_before) {
		module_classes.erase(name);
	}
}

// Cloth, hair, fluids and the like run beside any physics engine, so a scene can need the module when the engine isn't PhysX.
void PhysXExportPlugin::_export_file(const String &p_path, const String &p_type, const HashSet<String> &p_features) {
	if (archs_without.is_empty() || p_type != "PackedScene") {
		return;
	}
	HashSet<StringName> used;
	ResourceLoader::get_classes_used(p_path, &used);
	for (const StringName &name : used) {
		if (module_classes.has(name)) {
			scenes_without.push_back(vformat("%s (%s)", p_path, name));
			break;
		}
	}
}

void PhysXExportPlugin::_export_end() {
	const Ref<EditorExportPlatform> platform = get_export_platform();
	if (!scenes_without.is_empty() && platform.is_valid()) {
		constexpr int NAMED = 5;
		const int more = scenes_without.size() - NAMED;
		platform->add_message(EditorExportPlatform::EXPORT_MESSAGE_WARNING, "PhysX",
				vformat("On %s devices these scenes lose their PhysX nodes, which have no 32-bit build: %s%s.", archs_without, String(", ").join(scenes_without.slice(0, NAMED)), more > 0 ? vformat(" and %d more", more) : String()));
	}
	archs_without = String();
	scenes_without.clear();
}

void PhysXExportPlugin::_export_begin(const HashSet<String> &p_features, bool p_debug, const String &p_path, int p_flags) {
	// 32-bit Android templates hold no PhysX (config.py). Said here, or it would only show on such a phone.
	archs_without = String();
	scenes_without.clear();
	for (const char *arch : { "arm32", "x86_32" }) {
		if (!p_features.has("android") || !p_features.has(arch)) {
			continue;
		}
		archs_without += archs_without.is_empty() ? String(arch) : String(" and ") + arch;
		Vector<String> on_device; // what the setting reads there
		on_device.push_back("android");
		on_device.push_back("mobile");
		on_device.push_back(arch);
		const String engine = ProjectSettings::get_singleton()->get_setting_with_override_and_custom_features("physics/3d/physics_engine", on_device);
		const Ref<EditorExportPlatform> android = get_export_platform();
		if (engine == "PhysX" && android.is_valid()) {
			android->add_message(EditorExportPlatform::EXPORT_MESSAGE_WARNING, "PhysX",
					vformat("PhysX 5 has no 32-bit build: on %s devices this game runs the default 3D physics engine. Untick that architecture, or choose its engine with physics/3d/physics_engine.%s.", arch, arch));
		}
	}

	const bool windows = p_features.has("windows");
	const bool linuxbsd = p_features.has("linux");
	if (!windows && !linuxbsd) {
		return; // The module's libraries are only built for Windows and Linux.
	}

	LocalVector<ModuleLibrary> libraries;
#ifdef GODOT_PHYSX_BLAST
	const char *blast_missing = "the exported game will not start (Blast is linked at load time)";
	libraries.push_back({ "NvBlast.dll", "libNvBlast.so", blast_missing });
	libraries.push_back({ "NvBlastGlobals.dll", "libNvBlastGlobals.so", blast_missing });
	libraries.push_back({ "NvBlastExtAuthoring.dll", "libNvBlastExtAuthoring.so", blast_missing });
	libraries.push_back({ "NvBlastExtShaders.dll", "libNvBlastExtShaders.so", blast_missing });
#endif
#ifdef GODOT_PHYSX_GPU
	libraries.push_back({ "PhysXGpu_64.dll", "libPhysXGpu_64.so", "the game will run PhysX on the CPU, without GPU dynamics" });
#endif
#ifdef GODOT_PHYSX_FLOW
	libraries.push_back({ "nvflow.dll", "libnvflow.so", "NVIDIA Flow (PhysXFlow3D) will stay inert" });
	libraries.push_back({ "nvflowext.dll", "libnvflowext.so", "NVIDIA Flow (PhysXFlow3D) will stay inert" });
#endif

	// The folder of the export template this export uses: the libraries must
	// come from the same build as the template, for the target platform.
	String template_dir;
	const Ref<EditorExportPreset> preset = get_export_preset();
	if (preset.is_valid()) {
		const String custom = preset->get(p_debug ? "custom_template/debug" : "custom_template/release");
		if (!custom.is_empty()) {
			template_dir = custom.get_base_dir();
		}
	}
	if (template_dir.is_empty()) {
		template_dir = EditorPaths::get_singleton()->get_export_templates_dir().path_join(GODOT_VERSION_FULL_CONFIG);
	}

	// One warning per feature (Blast has four libraries), listing what's missing.
	const Ref<EditorExportPlatform> platform = get_export_platform();
	LocalVector<String> missing_effects;
	LocalVector<PackedStringArray> missing_files;
	// Linux libraries share names across architectures, so a templates folder holding several
	// keeps each architecture's in its own subfolder (linux_x86_64/, linux_arm64/, as the
	// release's export templates do); a folder with only one keeps them beside the template.
	String lib_dir = template_dir;
	if (linuxbsd) {
		for (const char *arch : { "x86_64", "arm64", "arm32", "x86_32", "rv64", "ppc64", "loongarch64" }) {
			if (p_features.has(arch)) {
				const String sub = template_dir.path_join(String("linux_") + arch);
				if (DirAccess::exists(sub)) {
					lib_dir = sub;
				}
				break;
			}
		}
	}
	for (const ModuleLibrary &library : libraries) {
		const String path = lib_dir.path_join(windows ? library.windows : library.linuxbsd);
		if (FileAccess::exists(path)) {
			add_shared_object(path, Vector<String>(), String());
			continue;
		}
		const String effect = library.missing;
		int64_t i = missing_effects.find(effect);
		if (i < 0) {
			missing_effects.push_back(effect);
			missing_files.push_back(PackedStringArray());
			i = missing_effects.size() - 1;
		}
		missing_files[i].push_back(path.get_file());
	}
	if (platform.is_valid()) {
		for (uint32_t i = 0; i < missing_effects.size(); i++) {
			platform->add_message(EditorExportPlatform::EXPORT_MESSAGE_WARNING, "PhysX",
					vformat("Not found next to the export template, so not exported: %s. Without %s, %s. Copy %s into %s from the build that made the template (see the PhysX module README, \"Exporting a game\").",
							String(", ").join(missing_files[i]), missing_files[i].size() > 1 ? "them" : "it", missing_effects[i], missing_files[i].size() > 1 ? "them" : "it", lib_dir));
		}
	}

	// The PhysX SDK is compiled into the template and NvBlast / PhysXGpu /
	// Flow ship as binaries: BSD-3-Clause requires the notice to go with them.
	const String license_path = EditorPaths::get_singleton()->get_cache_dir().path_join("godot_physx").path_join("PHYSX-LICENSE.txt");
	DirAccess::make_dir_recursive_absolute(license_path.get_base_dir());
	Ref<FileAccess> f = FileAccess::open(license_path, FileAccess::WRITE);
	if (f.is_valid()) {
		f->store_string(String::utf8(GODOT_PHYSX_LICENSE_TEXT));
		f.unref();
		add_shared_object(license_path, Vector<String>(), String());
	}
}
