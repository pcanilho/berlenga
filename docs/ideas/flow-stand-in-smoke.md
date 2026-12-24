# Stand-in smoke where Flow can't run

Flow's shaders need untyped storage image reads, 1,024-thread workgroups and 16-bit types
([physx-mobile.md](physx-mobile.md), "Flow on phones"). On a GPU without them, and on the Compatibility renderer, every
Flow node used to draw nothing: no chimney smoke, dust, steam or fire. `PhysXFlow3D` now moves the gas as puffs on the
CPU there, from the same emitters and settings, so all the nodes built on it work unchanged.

`physics/physx_3d/flow/simulation`: Auto (Flow, or puffs where it can't run), Flow, Puffs. `max_puffs` caps each node's
puffs: 256, or 128 on phones.

## What others do (newest first)

- **007 First Light, "Smolder"** (Mueller, SIGGRAPH 2026 Advances): ray-marched baked volumes, scaled down to Series S and
  Steam Deck so there is no second system for weak hardware. Its floor is well above a phone without Flow's features,
  and its gas doesn't react to a moving source.
- **Real-time neural six-way lightmaps** (arXiv 2604.03748, 2026): a network relights simulated smoke as six-way maps. It
  needs the simulation we lack, and was timed on a desktop card only.
- **Unity six-way lighting, Unreal sprites**: baked flipbooks on particles stay the shipped answer on phones. A flipbook
  is one plume, seen from one side; our effects change size, wind, heat and colour while they run.
- **Fluid grids on phones**: none found shipped.

So the look is the shipped one (few, large, six-way lit cards) and the motion comes from the model dispersion work uses
for plumes, which is cheap and takes the same inputs as Flow.

## Motion

Each puff is a slice of an integral plume (Morton, Taylor and Turner 1956), followed with the gas.

- Air is drawn in at 0.1 times the speed along the plume relative to the wind plus 0.5 times the wind across it: the
  additive form most plume models share, with the values Devenish et al. (2010) gave (table in Costa et al. 2016, the
  eruptive column intercomparison). It widens the puff and thins and slows it. Once it drifts with the wind it spreads by
  0.07 m a metre (Briggs, open country, neutral air).
- Burning, cooling, lift and the loss of smoke follow Flow's own shader (`AdvectionCommon.hlsli`) and settings.
  Hot gas rises and cools with `combustion` off too (issue #780, Flow patch 0017).
- What leaves an emitter is followed through it: gas crosses the shape while the couple rate pulls it to the emitter's
  values and it burns and rises.
- Eddies: an Ornstein-Uhlenbeck velocity a puff (Thomson 1987), as Lagrangian dispersion models use. Half a plume's
  measured turbulence; all of it on separate puffs tore columns apart.
- Ground: a height a metre, from the floor, the terrain source or a ray, kept a second. Walls: a ray ahead of each puff
  every fourth step.
- Smoke is conserved, so opacity isn't tuned: a card's optical depth is its puff's smoke times `smoke_density`.

## Drawing

- One MultiMesh of cards sorted back to front, stretched along their way where a puff is longer than it is wide.
- Eight lumps of noise-shaped smoke are baked at first use on worker threads into a 512x256 six-way sheet: light left
  after the smoke in front, from six sides.
- Puffs shade each other: for each, the optical depth of the others along the six axes, a quarter of them a frame. It
  works for every light and the sky, needs no shadow map, and was what brought the colour to Flow's.
- Colour: thin smoke returns one scatter's albedo, thick smoke a deep cloud's (van de Hulst's half-space fit). Dust set
  up with the weather's near-white albedo per scatter turns tan as it thickens, as Flow's does.
- They cast the smoke shadows ([smoke-shadows-six-way.md](smoke-shadows-six-way.md)) where those are on.
- No depth copy: cards thin out toward the ground by its known height. Against a wall they are cut.

## Checked (lavapipe, docs/bench/flow_puffs)

The same emitter by Flow and by puffs, Mobile, 640x360. Brightness is the mean linear green of the most changed pixels.

| Case | Flow | Puffs |
|---|---|---|
| Hot column, top of the smoke | 11.2 m (blocks) | 12.5 m |
| Hot column, brightness | 0.065 | 0.061 |
| The same in a 2 m/s wind, top | 8.0 m | 9.2 m |
| The same in a 2 m/s wind, brightness | 0.099 | 0.112 |
| Heavy dust, brightness | 0.035 | 0.029 |
| Flame, brightness | 0.300 | 0.347 |

Moving 100 puffs took about 0.1 ms on one desktop core. No phone has run it.

Not matched: curls and holes inside the plume, smoke filling a room (a puff stops at a wall but doesn't pile up),
cloth and moving bodies stirring it, light from flames onto the smoke beyond the fire light, heat shimmer.

Under the path tracer the cards draw, but it follows four transparent layers a ray
(`rendering/pathtracing/max_transparency_layers`), so a deep plume comes out thinner than in raster. A GPU that traces
paths runs Flow, so this only shows with `simulation` set to Puffs.
