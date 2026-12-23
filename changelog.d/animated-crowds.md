### Added

- Animated crowds on a MultiMesh: `BakedBoneAnimation` bakes an `AnimationPlayer`'s clips of a skinned mesh to skin matrices, and `MultiMesh.baked_animation` plays them per instance (clip, rate, offset and a blend to a second clip on a shared phase), written on the GPU each frame as instance bones, so hundreds of characters draw, cull, pick LODs and cast shadows as one MultiMesh on Mobile and Forward+ (#660).
