# Shadow casters nobody sees the shadow of, on Mobile

24 Dec 2026. A sun cascade is a square round a slice of the camera's view, so most of what stands in it shades ground out
of view. Forward+ leaves those casters out, per record of a MultiMesh, from the depth of its prepass
(docs/ideas/gpu-driven-plants.md, step 5f). Mobile has no prepass and drew every record in every cascade. Since planted
trees have their leaves there, that was 13 million triangles a frame in the bamboo meadow.

## Latest first (checked 24 Dec 2026)

- **Unreal 5.7 and 5.8**: virtual shadow maps mask their pages with the receivers seen
  (`r.Shadow.Virtual.UseReceiverMaskDirectional`, on by default), from this frame's depth. Its mobile renderer uses
  cascades without a mask.
- **Shipped phone games** (docs/ideas/mobile-shadow-budget.md: Neverness to Everness 2026, Delta Force 2025, HypeHype
  2024): kept tiles, fewer cascades, grass that casts nothing. None describes a receiver mask.
- No newer source was found for one without a prepass. The technique is Bittner, Mattausch, Silvennoinen and Wimmer,
  "Shadow Caster Culling for Efficient Shadow Mapping" (I3D 2011), in its **receiver bounding volume** variant: the boxes
  of what the camera sees, not their pixels, are drawn into the mask.

Considered and dropped:

- *Last frame's depth*: what comes into view this frame is missing from it, so its shadows would come a frame late. A tiler
  would also have to store the depth, which it otherwise throws away.
- *A depth prepass*: it doubles the draws (HypeHype).
- *The planes of the view's volume swept to the light*: they count the sky above the plants as a receiver, and with a low
  sun that is most of the cascade.

## How it works

The culling (`RendererSceneCull::_cull_hidden_shadow_casters()`) already masked whole instances this way, but a receiver
marked one box in the light's view, and a terrain tile or a field of grass is larger than the view.

1. The part of the view a cascade serves is cut into cells: 8 slices of depth, 8 columns, 4 rows. A receiver marks only its
   share of each cell it touches. A cell's mark is no larger than the cell itself seen from the light.
2. Receivers with about the same footprint are joined first (a planted cell holds several fields in several forms).
3. The marks make a grid of 64 x 64 per cascade: the deepest receiver from the light in each. An instance or a record
   stays if a cell under it holds a receiver deeper than its nearest point.
4. Mobile's cull shader reads the grids from one buffer (binding 8) and drops a record before it gets a level of detail.
5. Volumetric fog reads a cascade in the air: there every cell up to the fog's length counts whole.

**Cascades kept for later frames** serve cameras that have moved on. Their cells grow by what the camera may move and turn
until they are drawn again, and take their receivers from a frustum grown as much, whatever an occluder hides now. The
move allowed is 1.5 times the last frame's, from 0.25 m to 2 m. With the fixed 0.25 m of Forward+, whose depth cannot show
what a longer move uncovers, a vehicle would have every cascade drawn in every frame.

The nearest cascade is masked too: a box holds its blades' tips, where Forward+'s depth samples lost some.

Forward+ marks its instances by the same cells now. Its grids for records still come from the depth.

## Results (Mobile, in software, 24 Dec)

| | Shadow triangles a frame before | After |
| --- | --- | --- |
| Bamboo meadow, `--bamboo-shot --weather --wind=7,0`, 160x90 | 13,046,492 | 5,501,814 |
| `mobile_parity --subject=field` | 202,000 | 83,000 to 111,000 |
| `mobile_parity --subject=grass` | 545,000 | 359,000 |

`docs/bench/shadow_receivers` walks and turns a camera through fields of swaying poles and compares frames with and without
the culling: the same to the pixel with fog, a sun 2 degrees wide, a glass pane, a sun at 8 and at 60 degrees, at 0.9 m
and 4 degrees a frame, and without cached shadows. It leaves out 20 to 60% of the shadow triangles there.

The grids cost the main thread 0.4 to 0.9 ms in the meadow, on a shared cloud CPU: about 800 receivers this frame and 1,200
for the kept cascades, joined into 180 and 275 boxes. Not timed on a phone.

**Which cascades are drawn.** `BERLENGA_MM_CULL_STATS=1` lists each shadow view by its width. The two far cascades take
turns, as they should, whatever sways in them. The meadow's numbers above are from a frame in which a new `GrassField3D`
worked out its far colour in a view of its own. That view drew into the same atlas, so all four cascades were drawn. It has
an atlas of its own since (docs/ideas/shadow-atlas-per-view.md).

**What it does not see.** Something that appears while a cascade is kept (a streamed tile, a spawned mesh) was not among the
receivers marked, so it can miss a caster's shadow until that cascade's next turn, at most three frames later. Forward+'s
masks have the same gap.

**Off by itself:** in reflection probes, on headsets (two eyes), under path tracing, with an orthographic camera in fog,
and below 8 storage buffers a stage, where Mobile culls no records (`--verbose` says so). `shadow_views_masked` in
`RenderingServer.get_perf_feature_counters()` counts the cascades masked.

Not timed on a phone.
