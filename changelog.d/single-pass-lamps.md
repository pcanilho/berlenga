### Added
- Spot and omni lights draw what moves in their shadows in one pass over all of their faces, and a mesh that several faces see is one instanced draw. Scenes where many lamps light many moving objects record fewer than half the shadow draws. Setting `rendering/lights_and_shadows/positional_shadow/single_pass_lamps`, on by default; Forward+ only.

### Fixed
- An object with double-sided shadows and one without, sharing a mesh and a material, no longer flicker between each other's shadow: they were joined into one draw that took the culling of whichever came first.
