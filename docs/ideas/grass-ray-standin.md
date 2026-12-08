# Grass stand-in for path traced rays (8 Dec)

Problem: GrassField3D blades are shaped in vertex(), so their rest mesh (a unit strip) is no stand-in and they never
rest. Every grass tile in the TLAS is a per-tile capture with its own merged BLAS. The capture budget
(capture-memory-budget.md) now counts them, but it cannot shrink them: on the grass bench with a 64 MB budget they took
204-228 MB (frame graph thread), and on the bamboo shot the never-resting part is 0.3-0.5 GB estimated. Far tiles are
also the costly ones to trace (thin, dense, many leaf nodes per pixel).

## Sources (latest first)

- NVIDIA, van Antwerpen, Gautron, Biddulph, Kubisch, Schmid, Stich, "Real-time Path Tracing of Massive Dynamic
  Foliage" (HPG 2026, DOI 10.1145/3820021; summary Jon Peddie Research). It traces 60 M animated plants at 60 fps on a
  4090. Past an animation cutoff plants become rigid instances. Small distant plants are stamped into the terrain
  geometry. Large distant plants bake into one aggregate mesh per group. The last LOD is three OMM planes per plant.
  Transitions use screen-space error: 1 px for edge contraction, 4 px for OMMs and instance merging.
- AMD, Gruen, Benthin, Kern, McAllister, "Ray Tracing Massive Amounts of Animated Geometry" (HPG 2026, DOI
  10.1145/3820014): tetrahedral cages. They don't apply to blades, whose shape is the vertex() itself.
- Unreal Engine 5.7 foliage: ray tracing proxies for Nanite foliage, and WPO stops past a culling radius
  (r.RayTracing.Geometry.*WPO*). Same rule: far foliage does not animate in rays.
- This engine's ray proxies (plant-ray-proxies.md, plant-ray-proxies-rt.md) and camera band (ray_proxy_camera_pixels):
  per-mesh static stand-ins that take diffuse bounces, and from N px the camera and shadows too.

No shipped title says it traces individual blades far away. All three sources replace small far foliage with static
geometry under a pixel-error rule.

## Design (to agree with the plants thread)

1. Per tile, a static sward shell: the tile's terrain patch lifted to the blades' mean height, with their mean albedo and
   coverage. NVIDIA stamps into the terrain; a shell above it keeps the terrain's own BLAS untouched. Opaque where the
   coverage is dense. Elsewhere an opacity micromap from the coverage map, two-state on indirect rays. The plants thread
   owns its shape and material, as with PlantGenerator's stand-ins.
2. Renderer: a per-instance proxy, RenderingServer.instance_set_ray_proxy(instance, mesh, size). A MultiMesh tile's
   proxy is one mesh for the whole instance, not a per-copy blade proxy. It reuses the camera band. Past the band's
   pixel size (blade width), the tile's blades leave the TLAS and its captures, and the shell takes camera, shadow and
   bounce rays. Below it, the shell takes diffuse bounces only (RT_PROXY_BIT), as plant proxies do.
3. One shared static BLAS per shell, built once and compacted. It is never captured, so the never-resting reserve
   falls by the far tiles' share.
4. A/B on the grass bench and the bamboo shot. Judge it on crops vs raster at 45 dB, the capture reserve and trace time.
   No visual loss is the gate, as always.

## Bounce lane for linked shells (8 Dec)

The plants thread's lavapipe A/B (grass bench, 480x270, 2 spp, union shells over the layer tiles) found the shells on the
diffuse-bounce lane brightened the near sward by 11-16%: bounce rays start on blades inside the shell volume and escape
through its top, or meet sunlit shell tops and sides where the real sward interior is shaded. Plant proxies don't do
this because their cards are the plant's own surfaces. So an instance-linked proxy (instance_set_ray_proxy_instance)
leaves the bounce lane below the full camera band (RT_PROXY_BAND_ALL) and its targets keep their exact surfaces on it;
the shadow band is unchanged. Their run with that rule: near sward equal to no shell (38.8 dB, row means equal), far
sward within 3% at ray_proxy_camera_pixels 1, merged BLAS 1396 -> 1328 MB, pending surfaces 307 -> 0. Bench
ray_proxies --mm --instance-proxy --shared-proxy --bounces=2: on vs off now within run-to-run noise (2691 vs 2601 px,
same mean); before, 21079 px.
