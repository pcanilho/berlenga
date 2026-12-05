# ReSTIR Enhanced: is it worth it? (light pass, 2 Dec 2026)

Superseded by restir-pt.md (4 Dec 2026): at 1 sample per pixel feeding Ray Reconstruction, full ReSTIR PT Enhanced is
the plan.

## Verdict

Not worth a full ReSTIR PT rewrite for our scenes. Worth one GPU bench of the reuse we already have, then turning
on what pays.

- **Foliage, daylight:** direct sun and sky dominate, and reuse measured nothing outdoors (city street 26.99 to
  27.05 dB). Spatial reuse is weakest on fine geometry: RTXDI needed a new neighbour selection (CGNS, 3.1) just
  for foliage. That is a risk to the rule that path tracing must not lose detail.
- **Night, many small lights:** light reuse gave +1.2 dB at 1 spp and +0.2 dB at 4 spp on the 400-light plaza, 0 on
  the 300-lamp street. Our light grid with visibility memory already resamples 16 candidates per hit, so little is
  left; the rest is visibility, and reusing visibility darkens soft shadows.
- **Interiors (office, metro):** indirect reuse is the big win: the window-lit room goes 22 to 28 dB at 1 spp,
  and 4 spp with reuse beats 64 spp without. Enhanced adds +1.8 dB on glossy floors.

ReSTIR PT Enhanced (Lin, Kettunen and Wyman, I3D 2026) claims 2 to 3x over ReSTIR PT, not over our path tracer.
Its remaining parts (hybrid shift with replay for glossy first hits, unified direct and indirect reservoirs,
reciprocal neighbours) need a replayable path from the first hit: a rewrite of the trace, for gains mostly on
glossy interiors.

## Inventory

Built, measured on lavapipe, off by default, compiled in only while on (28ab5ba8):
- `light_reuse`, ReSTIR DI (37651bc5, #213): primary hit, positional lights, temporal + 2 spatial, GRIS weights.
- `indirect_reuse`, ReSTIR GI (2aea24f5, #227): first bounce, diffuse lobe, one visibility ray.
- `indirect_reuse_enhanced` (f4bece2d): Enhanced's footprint reconnection and duplication-map history cap.
Notes: light-reuse.md, indirect-reuse.md.

Measured once on the PC (RTX 4090, 23 Nov, metro and roof at night): indirect reuse, plain and enhanced, about
1.7 ms slower per frame than off. Unverified: the other shots' cost, behaviour under DLSS Ray Reconstruction, city and plaza with
Enhanced (crash in lavapipe).

Never implemented: full ReSTIR PT (hybrid shift, random replay), unified reservoirs, reciprocal spatial reuse,
RTXDI 3.1's CGNS, DLSS-RR decorrelation and firefly replacement, reuse for sun and sky or later bounces, the RTXDI
SDK itself. A community fork (iniside, 5f9177d4, Sep 2026) began an RTXDI DI integration and stopped after a
rejected review, never run on a GPU; not ours.

## Next step (cheap)

PC queue: the room, plaza, city street and a foliage shot, each with the three switches off and on, under DLSS
RR: GPU ms, PSNR against 1024 spp, and 100% crops of foliage and soft shadows. Turn on by default what improves
quality at small cost and loses no detail. Paulo (22 Nov): the Enhanced rules go on by default once their cost is
small; the rest of ReSTIR PT Enhanced, if ever, in slices after the profile.

## Sources

- Lin, Kettunen and Wyman, "ReSTIR PT Enhanced", I3D 2026 (research.nvidia.com/labs/rtr/publication/lin2026restirptenhanced).
- NVIDIA RTXDI: Doc/RestirPT.md and ChangeLog (3.0.0 adds ReSTIR PT; 3.1.0 adds DLSS-RR decorrelation and CGNS for foliage).
- Ouyang et al., ReSTIR GI, HPG 2021; Bitterli et al., ReSTIR DI, SIGGRAPH 2020; Lin et al., GRIS, SIGGRAPH 2022.
