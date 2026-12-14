# Rigid shadow reuse (positional lights)

14 Dec 2026. Setting `rendering/lights_and_shadows/positional_shadow/rigid_motion_reuse` (on).

## Why

A scene that slides its level under a still camera (a ride: the city moves past a still train) moves every
lamp and every caster under it each frame. Each light move called `make_shadow_dirty()`, so every shadowed
lamp redrew all its casters each frame (or every 2nd-4th frame for the movers' part). Measured on a metro ride
(raster, 1920x1080): 12,650 of 13,889 draw calls were shadow maps, 48 shadowed lamps, the frame CPU-bound at
34 ms with the GPU done in 7 ms (RTX 4090). The directional light's cascades were 13 of those draws.

## What shipped engines do

- Unreal virtual shadow maps: cached pages per light; moving a local light invalidates all its pages
  (UE 5.5-5.7 docs, "Virtual Shadow Maps", cache invalidation). Unreal expects lights on moving platforms to
  pay a full redraw, and recommends world origin shifts rarely.
- HDRP: punctual light shadows with update mode OnEnable/OnDemand cache the map; a moved light needs a
  RequestShadowMapRendering.
- Neither keeps a shadow when the light and its casters moved together, though the map is drawn in the
  light's own space and nothing in it changed.

## What this does

- A positional shadow map is drawn in the light's own space (a spot light's frustum; an omni light's cube faces,
  `light_transform * looking_at(face)`, turn with it). A still caster's part of it depends only on the caster's
  transform relative to the light, so that is what is compared, not either one's world motion.
- Each light keeps, per caster it pairs with, that relative transform (`InstanceLightData::rigid_relations`,
  erased on unpair): as drawn into the still casters' part, or as at the caster's last move relative to the light
  since. When the light's shadow is updated, each caster's relation this frame is compared with it:
  - moved: some point of the caster is more than a quarter texel from where it was. Bound: the origin's move plus
    the axes' change (Frobenius) times the furthest local AABB corner; the texel at the caster's nearest distance
    from the light (`texel_uv * 2 tan(half angle) * d` for a spot, `texel_uv * 4 * d` for an omni's cube, drawn at
    half the atlas slot). The relation is then taken as the new one and the caster counts as moving for this
    light for SHADOW_MOVING_FRAMES;
  - a caster first met (new pair) counts as moving unless neither it nor the light moved in the world lately;
  - when the still part is redrawn, the relations of the casters drawn into it are set to this frame's, so a
    still caster is always measured from where its shadow was drawn, and slow creep adds up to a move.
- Nothing is kept per instance or per frame outside the lights: a light that is not drawn (no shadowed lamp in
  view) does no work, and the comparison is made only for casters met by a shadow update.
- A light's own move no longer dirties its still part (`make_shadow_dirty_moving`), only a change of its base
  (range, angle, shadow settings) does. A caster whose mesh, materials or visibility changed (not only its
  transform) is met again as new by its lights.
- The still set is counted once per light update, not per cube face: which faces a still caster's box falls in can
  flicker with rounding where the box touches a face's edge (adding nothing to that face). Counted per face, an omni
  light's still part was redrawn most frames (test scene with lamp housings: 211 shadow draws, now 14).
- A caster entering or leaving a light's range (the still train under a sliding lamp, a passing car) no longer
  redraws the light's still part: it is redrawn when the set of still casters itself changes (a signature of
  them, kept per light), not when the set of moving ones does.
- A light that moved is not held back by moving_caster_update (its matrices changed).
- Animated casters (particles, skinned or morphed, animated materials) are always moving, as before.
- Directional lights are unchanged (their cascades follow the camera, see shadow-caching.md). Dual paraboloid
  omni and area lights draw no cached shadow and are unchanged.

Off: any light move redraws its whole shadow, as before.

## Review (14 Dec)

The first version compared each frame's world moves of a light and its casters (1 mm), kept a list of moved
instances and per-instance fields, and stopped culling cached shadows to the camera. The shadow owner asked for
the relative transform since the still part was drawn (no per-frame tolerance creep), no list that grows while no
lamp is drawn (free() was O(n) in it), nothing added to Instance, and the camera culling left as it was.
