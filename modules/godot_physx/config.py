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

    # Phones: PhysX 5 has no 32-bit build, so arm32 and x86_32 templates leave the module
    # out, and so does a build for a CPU, or for the iOS simulator, that this SDK holds no
    # libraries for (build_physx.py --platform android|ios|ios-simulator).
    if platform in ("android", "ios"):
        if env["arch"] not in ("arm64", "x86_64"):
            return False
        sdk = _physx_sdk_path()
        wanted = "ios-simulator" if env.get("ios_simulator", False) else platform
        marker = os.path.join(sdk, "godot_platform.txt")
        built_for = open(marker).read().strip() if os.path.isfile(marker) else ""
        cpu = "aarch64" if env["arch"] == "arm64" else env["arch"]
        if built_for != wanted or not os.path.isdir(os.path.join(sdk, "bin", "linux." + cpu)):
            print(
                "godot_physx: the PhysX SDK at %s is %s, not for %s %s: module left out."
                % (sdk, "for " + built_for if built_for else "not a phone build", wanted, env["arch"])
            )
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
    ]


def get_doc_path():
    return "doc_classes"
