def can_build(env, platform):
    # Phones and browsers' phones read ASTC; everything else reads BC7. Built into the export templates too, unlike cvtt:
    # a game that scans or bakes its textures at run time compresses them on the player's computer.
    return env.editor_build or platform not in ("android", "ios", "visionos", "web")


def configure(env):
    pass
