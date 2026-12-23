# Shadows on phones: what others spend, what ours cost

23 Dec 2026. Cached maps are in docs/ideas/mobile-shadow-caching.md; this is what they left: how much is drawn into the
maps, in how many render passes, and the contact the maps' texels cannot hold.

## Latest first (checked 23 Dec 2026)

- **Neverness to Everness** (Hotta, 2026; Inven Global article 25007): cascades near, and past them layered shadow maps
  anchored to the camera whose tiles are updated over several frames and reused.
- **Delta Force** (Jiao Hang, GDC 2025, "Performant"): on phones grass casts and receives no shadow map, its darkening
  baked in vertices; far trees leave the cascades.
- **HypeHype** (SIGGRAPH 2024, Moving Mobile Graphics): three cascades in one render pass, a viewport each, one 2048²
  D16 atlas, 3.4 ms on a Mali-G57 MP2. No depth prepass: it doubles the draws.
- **Arm, "Mori to Nanite: billions of triangles on mobile"** (June 2026): a mesh of 634,000 triangles ran at 5 fps whole
  and at 38 fps drawn by clusters on a Mali-G925.
- Unity 6's documentation: a point light's shadow is six spot lights', to be avoided on phones.
- Arm's and Qualcomm's guides: D16 (compressed), as few render passes as possible, opened without loading; a tiler runs
  the vertex work twice, so what the maps cost is triangles first.

## Ours against that

At the phone settings (`.mobile` overrides: a 2048² sun atlas, 16 bit) the maps and their kept layers are about 28 MB, so
memory is not where to cut. A desktop launch of the Mobile renderer does not take the `.mobile` overrides and reports
four times the sun's part. Already there: 16-bit maps, kept cascades and lamps, half of the far cascades a frame, casters
out of sight left out, detail levels by the map's texels.

Missing, against Forward+ and the games above:

| What | Now |
|---|---|
| `SHADOW_TEXEL` was 0, so grass never thinned in shadows (docs/ideas/grass-shadow-lod.md) | each blade record is thinned by the GPU cull and widened to match, as in Forward+ |
| The meshes made for shadows alone, and the shadow mesh of a surface with its own material, were never used | both are, for MultiMeshes and single meshes |
| A render pass for each cascade | those that lie side by side and are drawn the same way share one, a viewport and a scissor each |
| No contact between small things and the ground, under a map's texel | Forward+'s screen-space sun shadows |
| Heavy meshes drawn whole | not yet, see below |

**Grass keeps its shadow** where Delta Force drops it: thinned, it costs a sixth, and dropping it is a visible loss.

**Screen-space sun shadows** read the depth, and a prepass costs a tiler the opaque geometry a second time. So
`rendering/lights_and_shadows/mobile/screen_space_shadows` defaults to With Depth Prepass: they are drawn where SSAO has
the prepass drawn anyway. Low and Medium turn them off, Ultra draws the prepass for them. Not with MSAA or in stereo, as
in Forward+. `BERLENGA_SCREEN_SPACE_SHADOWS=0|1` forces them for a test.

**Render passes.** The passes that put a kept layer back come after every kept layer is drawn. A run of them joins while
its squares fill their common rectangle: a rectangle with a gap would have to load what lies in it. Two cascades side by
side join; the frames that draw three of the four cascades take two passes.

## Checked in the cloud (software Vulkan, no times)

| Bench | Before | Now |
|---|---|---|
| mobile_parity grass, shadow triangles a frame, settled | 201,096 | 32,536 |
| the same against Forward+'s picture | 32.7 dB | 33.0 dB |
| shadow_cache, sun passes a frame, `--cached=0` | 4 | 1 |
| shadow_cache pictures: kept, `--mobile-restore=copy`, `--cached=0`, `--splits=2` | | identical |
| mobile_smoke lit, far, msaa pictures | | identical |
| mobile_smoke ssao against Forward+'s picture | 43.6 dB | 45.5 dB |
| lit and far, the shadows forced on without SSAO | 45.3 and 43.9 dB | 45.6 and 46.6 dB |

shadow_cache's kept run settles into one of two pictures (181 pixels of 230,400 apart) from launch to launch, with this
change and without it; each picture of one build is found in the other, pixel for pixel. Plants and VegetationField3D
draw the same triangles as before at the subjects' distances.

Times need a phone: docs/ideas/mobile-phone-checks.md.

## Next: heavy meshes by clusters

Counted in mobile_parity's plants subject: one TreeGenerator tree 20 m off, its crown above the frame, is 3.35 of the 3.5
million triangles the camera draws and 5.3 of the shadows' 5.5 million. Forward+ culls it by clusters to 0.35 million for
the camera. The other subjects counted
(grass, river, falls, field, impostor, terrain) draw at most 141,000 triangles a frame from meshes of 4,096 or more, most
of them ground.
