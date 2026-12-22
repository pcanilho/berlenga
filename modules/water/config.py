# This file is part of Berlenga. SPDX-License-Identifier: MPL-2.0
# Water surfaces, rivers, wakes, spray, mist and the bodies that float on them. Needs no PhysX SDK, so it builds on
# every platform; the PhysX module adds Flow mist for waterfalls when it is present (found at runtime by class name).


def can_build(env, platform):
    if env["disable_3d"] or env["disable_physics_3d"]:
        return False
    env.module_add_dependencies("water", ["world"])
    env.module_add_dependencies("water", ["weather", "terrain_deform"], True)
    return True


def configure(env):
    pass


def get_doc_classes():
    return [
        "OasisSprings3D",
        "PhysXBoat3D",
        "PhysXBuoyancy3D",
        "PhysXLiveWater3D",
        "PhysXRiver3D",
        "PhysXSeaCaveWater3D",
        "PhysXWaterBubbles3D",
        "PhysXWaterMist3D",
        "PhysXWaterPusher3D",
        "PhysXWaterSpray3D",
        "PhysXWaterSurface3D",
        "PhysXWaterWake3D",
        "PhysXWaterfalls3D",
    ]


def get_doc_path():
    return "doc_classes"
