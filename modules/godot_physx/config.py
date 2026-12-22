import os

from SCons.Script import ARGUMENTS

_notified = False


def _physx_sdk_path():
    return ARGUMENTS.get("physx_sdk", os.environ.get("PHYSX_SDK", ""))


def can_build(env, platform):
    global _notified

    if env["disable_physics_3d"]:
        return False

    # The module links against an out-of-tree PhysX 5 SDK (it is not vendored).
    # With no SDK configured, quietly skip it so a stock build still succeeds.
    if not _physx_sdk_path():
        if not _notified:
            print(
                "godot_physx: no PhysX SDK configured, module disabled. "
                "Pass physx_sdk=<path> or set PHYSX_SDK, or run "
                "modules/godot_physx/misc/build_physx.py. See modules/godot_physx/README.md."
            )
            _notified = True
        return False

    # Phones: the CPU SDK is built for arm64 devices only (build_physx.py --platform
    # android|ios). PhysX 5 has no 32-bit build, and no SDK is built for the iOS
    # simulator or x86_64 Android emulators, so those templates leave the module out.
    if platform in ("android", "ios"):
        if env["arch"] != "arm64" or env.get("ios_simulator", False):
            return False

    env.module_add_dependencies("godot_physx", ["world"])
    return True


def configure(env):
    pass


def get_doc_classes():
    return [
        "PhysX",
        "PhysXParticleFluid3D",
        "PhysXGranular3D",
        "PhysXCloth3D",
        "PhysXSkinnedCloth3D",
        "PhysXChunkEmitter3D",
        "PhysXDestructible3D",
        "PhysXBlastAsset",
        "PhysXBlastAuthoring",
        "PhysXFlow3D",
        "PhysXFlowEmitter3D",
        "PhysXFlowRenderEffect",
        "PhysXGroundDust3D",
        "PhysXDustDevils3D",
        "PhysXHaboobFront3D",
        "PhysXRockDust3D",
        "PhysXBuildingFire3D",
        "PhysXDebrisSurge3D",
        "PhysXBurnable3D",
        "PhysXFireSpread3D",
        "PhysXCaveMist3D",
        "PhysXLensDirt3D",
        "PhysXLensFlare3D",
        "PhysXLensFlareSettings",
        "PhysXLightShafts3D",
        "PXTGI3D",
        "PhysXVehicle3D",
        "PhysXVehicleWheel3D",
        "PhysXWinch3D",
        "PhysXMotorcycle3D",
        "PhysXTank3D",
        "PhysXRiver3D",
        "PhysXWaterSurface3D",
        "PhysXBuoyancy3D",
        "PhysXBoat3D",
        "PhysXWaterWake3D",
        "PhysXWaterSpray3D",
        "PhysXLiveWater3D",
        "PhysXSeaCaveWater3D",
        "PhysXWaterPusher3D",
        "PhysXWaterMist3D",
        "PhysXWaterfalls3D",
    ]


def get_doc_path():
    return "doc_classes"
