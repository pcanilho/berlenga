def can_build(env, platform):
    return True


def get_opts(platform):
    from SCons.Variables import BoolVariable

    return [
        BoolVariable(
            "astcenc_export_templates",
            "Enable the astcenc ASTC encoder in export template builds, for textures compressed at run time (increases binary size)",
            False,
        ),
    ]


def configure(env):
    pass
