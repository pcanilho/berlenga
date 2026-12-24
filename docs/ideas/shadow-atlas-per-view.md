# A sun shadow atlas for each view

24 Dec 2026. Forward+ and Mobile. The sun's cascades are kept between frames in two ways (docs/ideas/shadow-caching.md): the
far ones are drawn every second or fourth frame, and each has a layer of its still casters. Both were lost whenever another
view with a sun was drawn, since all views wrote into one atlas and a light held one set of layers. Found by the thread
"Find performance techniques we're missing": while `GrassField3D` bakes its far colour in a view of its own, the meadow drew
80 of 80 cascades in 20 frames. Split screens, `SubViewport`s with a sun and reflection probes did the same for good.

## What others do (checked 24 Dec 2026)

- **Unreal 5.7** (virtual shadow maps): a directional light's clipmaps are per view, and all views' pages lie in one physical pool
  ([views](https://forums.unrealengine.com/t/what-rendering-features-are-supported-in-splitscreen-with-multiple-views/2722648)).
  Its cascades, without them, are per view too. Scene captures without shadows still emptied the main view's cache each frame,
  2.4 to 2.6 ms in one project; 5.7 keeps the cache through them
  ([thread](https://forums.unrealengine.com/t/potential-workaround-for-scenecaptures-causing-vsm-cache-invalidation-each-frame/2600436)).
- No newer source was found for engines that keep whole cascades.

So the established answer is state per view. Without pages, the pool is a set of whole atlases.

## What is built

- `ShadowViewSlots` (servers/rendering/storage) gives each viewport a slot when it first draws a sun with shadows, and takes it
  back after 60 frames without a draw. Eight slots, and slot 0, which is shared: by reflection probes, and by viewports
  when all eight are held. In the shared one the old rule holds: what another view has drawn over is drawn again.
- A slot has an atlas (made at its first draw, freed with the slot), and each light has its kept cascades, their places in the
  atlas, its still layers and its cascades' turns by measured cost per slot. The places differ between views that see a
  different number of suns: with one place for a light, the main view read its kept cascades where the other view had put its own
  (found in review; `--second-sun=1 --beside=same --beside-jump=1`, up to 4,414 of 57,600 pixels on Mobile, now none).
- Reflection probes no longer use still layers: each face looks another way, so each threw the last one's layer away, and the
  main view's too.
- Compatibility keeps its single atlas.

An atlas the size of a slice for each view inside one texture was dropped: every view's cascades would lose resolution as soon
as a second view appears.

## Results (lavapipe)

`docs/bench/shadow_cache`, 320x180, 1,500 still casters, 200 swaying plants, 20 sliding boxes, a second view with `--beside`.
Shadow objects drawn a frame for the main view:

| Beside it | Mobile before | Mobile after | Forward+ before | Forward+ after |
|---|---|---|---|---|
| nothing | 387 | 387 | 517 | 517 |
| a view with its own world (`world`) | 999 | 387 | 1,311 | 517 |
| a second view of this world (`same`) | 2,288 | 387 | 2,566 | 517 |
| a reflection probe updated always (`probe`) | 2,221 | 387 | 2,492 | 517 |

The main view's shots with a second view are now the same to the pixel as without it. Before, up to 1,536 pixels of 57,600
differed. With a probe and a sun that stands still, before and after differ in 2 pixels by 1 of 255 at most.

`mobile_parity --subject=grass`: while the far colour bakes, the two far cascades take turns again.

**Memory:** 32 MB for each further view at the default 4096 and 16 bits, 8 MB at Mobile's 2048, for as long as it is drawn. A
second view of the same world also has still layers of its own, a quarter of that for each cascade. One view alone takes what it took.

`--verbose` prints `Directional shadow atlas N made` and `freed`.

Not run on a real GPU.
