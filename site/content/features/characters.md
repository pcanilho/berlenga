---
title: "Characters"
weight: 114
group: "PhysX and characters"
summary: "Procedural gaze and foot placement on deforming ground, animated crowds, spring followers."
---

- **Gaze** (`GazeModifier3D`): eyes, head, neck and upper back share one look, eyes leading, with spring motion.
- **Foot placement** (`FootPlacementModifier3D`): feet plant on deformed ground and snow, with pelvis drop and slope tilt, and prints land where the feet land.
- **Resting off screen** (`Skeleton3D.modifier_update_mode`): skeleton modifiers can rest while the skeleton is hidden or off screen.
- **Animated crowds** (`MultiMesh.baked_animation`, `set_animated_instance()`, `apply_root_motion()`; `BakedBoneAnimation.bake()`; import option `crowd_animation/bake`; `rendering/mesh_lod/lod_change/crowd_pose_threshold_pixels`): a skinned mesh's animations are baked once, from a script or on import, and one MultiMesh plays them on hundreds of figures, each with its own clip, rate, offset and blend to a second clip; root motion walks them, figures are culled and change level of detail one by one, and far or hidden ones are posed only when it shows.
- **Far crowd figures as cards** (import option `crowd_animation/impostor`, off by default, or `MultiMesh.impostor`; `rendering/mesh_lod/lod_change/crowd_impostor_pixels`): a figure smaller than this on screen draws as a flat card baked for each pose and view, with its clip still playing, lit by the scene and casting shadows. Path traced views keep the mesh.
- **Own shader on crowd cards** (`AnimatedImpostor.material`; `#include "berlenga/crowd_card.gdshaderinc"`): a project's shader draws the cards, for baked lamps or a look per figure. The include cuts and places the card and fills in the figure's colour, normal and roughness.
- **Crowds between steps** (`MultiMesh.advance_animated_instances()`, `animated_instances_fraction`): a crowd moved in simulation steps draws smoothly in between. The GPU blends the two placements, for meshes and cards; `reset_animated_instance_interpolation()` lets a figure jump.
- **Spring followers** (`SecondOrderDynamics`): a spring-damper follower for procedural motion.
