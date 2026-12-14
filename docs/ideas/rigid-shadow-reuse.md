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

- Every light and shadow caster that moves records where its move started this epoch (the moves between two
  shadow updates). Before the positional shadows, `_resolve_rigid_shadow_motion` compares moves:
  - a light whose casters all moved by the same world-space motion (1 mm, 1e-4 per basis term) keeps its
    still casters' part: it is redrawn only for its new matrices, with the cached part reused;
  - a caster that did not move with its light (the still train under a sliding lamp, a car driving past)
    counts as moving relative to that light only, for SHADOW_MOVING_FRAMES, and is drawn as a moving caster;
  - omni lights (cube faces and paraboloids keep world axes) reuse only under translation; spot lights under
    any rigid motion. A light that turned, or a move from an epoch never resolved, redraws whole as before.
- A caster entering or leaving a light's range (the still train under a sliding lamp, a passing car) no longer
  redraws the light's still part: the still part is redrawn when the set of still casters itself changes (a
  signature of them, kept per light), not when the set of moving ones does. On the metro ride the train and
  traffic crossed lamp ranges every frame, so before this every lamp redrew whole every frame.
- With it on, a cached positional shadow no longer culls its casters to the camera frustum (the tight caster
  culling for dirty lights): its still part outlives the camera it was drawn for. Before, a static layer drawn
  while tight-culled stayed incomplete when the camera then moved.
- Directional lights are unchanged (their cascades follow the camera, see shadow-caching.md).

Off: any light move redraws its whole shadow, as before.
