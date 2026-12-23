def can_build(env, platform):
    env.module_add_dependencies("terrain_material", ["terrain_deform", "vegetation", "world"])
    return True


def configure(env):
    pass


def get_doc_classes():
    return [
        "TerrainMarking",
        "TerrainMaterial3D",
        "TerrainMaterialLayer",
    ]


def get_doc_path():
    return "doc_classes"
