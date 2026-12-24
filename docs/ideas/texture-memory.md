# Texture memory

Research and plan note, 13 Dec 2026. Item 4 of the optimisation coverage audit ("texture memory, research first:
RTX Neural Texture Compression, traced texture streaming"). Latest sources first.

## What the frames measured

- Meadow PT, 2560x1440 (8 Dec, RD memory line): textures 0.75 GB of the 14.1 GB the engine tracks (acceleration
  structures 6.4, buffers 6.3); the card showed 21.9-23.3 GB. Textures are not what fills the meadow's card.
- Valley S1 raster, 2560x1440 (8 Dec Nsight launch): textures 3.95 GB of 10.5 GB, render buffers included.
- The bench's run-time scan set (art d939b97): 125 maps, 90 of them 2048x2048 ground scans and 35 bark and wood
  scans. They are loaded from their files, never imported, as RGB8 with mipmaps; the device keeps RGB8 as RGBA8, so
  they hold 2.63 GB at 4 bytes a texel. Imported textures are BC compressed by the importer; these are not.

## Sources, newest first

- NVIDIA RTX Kit, October 2026 (SIGGRAPH blog, 29 Oct 2026): RTX Neural Texture Compression 0.10 beta (DirectX 12
  Agility SDK preview with linear algebra), RTX Texture Filtering 1.3 with Collaborative Texture Filtering. No
  shipped title or engine integration named.
- RTXNTC SDK (github.com/NVIDIA-RTX/RTXNTC), v0.10 beta. Three modes: inference on sample (decode in the shader
  through cooperative vectors, VK_NV_cooperative_vector on Vulkan), inference on load (decode once, transcode to
  BCn), inference on feedback (sampler feedback picks tiles, decoded to BCn in a tiled texture). About 5 bits a
  texel for a material bundle against 8 for BC7 alone (2.5 MB vs 12 MB BCn for a 2K bundle).
- Tom's Hardware NTC benchmark (11 Apr 2026): inference on sample costs 0.5-0.7 ms at 1440p on an RTX 5070 and
  about 2 ms at 4K on a 5060, one sample per pixel in a raster sample app; 85% less texture memory than BCn. 4090 not
  measured. No shipped game.
- GTC 2026 demo (XDA, 14 Apr 2026): 6.5 GB to 970 MB in a demo scene; UE5 integration expected late 2026.
- Lee, Zeichner, Li (Disney), "A Texture Streaming Pipeline for Real-Time GPU Ray Tracing", SIGGRAPH 2025 talk:
  primary hits write (texture, face, mip) requests to a feedback buffer, workers load the misses, a hash table maps
  requests to bindless slots, one-tap stochastic filtering (Pharr 2024) removes borders.
- Sampler feedback streaming (D3D12 Ultimate, Xbox Series): hardware MinMip feedback maps for reserved textures.
  Vulkan has no equivalent extension; engines on Vulkan write feedback from the shader instead.
- Godot 4.8 mip streaming (PR #113429) with the fork's path tracer ray-cone feedback is already on fork main
  (quality-and-budgets.md, b94b2d62): only textures imported as Texture2D Streamed take part.
- Block compression at import, the standard every shipped engine uses: BC7 for colour (1 byte a texel), BC5 for
  tangent-space normals, BC4 for single channels (half a byte); Unreal's TC_Default / TC_Normalmap / TC_Grayscale,
  Unity's and Godot's VRAM compression. Unreal keeps the compressed result in its derived data cache, keyed on the
  source's content, so an editor or game run that needs it compresses once.

## Decisions

1. **Compress the run-time scans' colour, roughness and height to BC7 (built).** They are the one large group of
   textures on the frame that no importer touched, and TerrainMaterial3D (the largest raster cost, whose hit shaders
   run the same reads in the path tracer) reads them several times a pixel. `scan_texture_create`
   (modules/terrain_deform/scan_texture_bc7.h) compresses with the importer's BC7 encoder (cvtt) and keeps the result
   in the world cache. The key is the image's bytes and a version of the encoder, not the build's code fingerprint
   (WorldCacheKey::CODE_KEY_STAGE_VERSION), so the pieces survive rebuilds, as Unreal's derived data cache keys a
   texture on its compressor's version. Setting `rendering/textures/scans/compress` (on).
   Measured on lavapipe (4 cores): the 70 ground maps at 2048 took 220 s to compress, a second launch read all of
   them from the cache in 6 s. Quality per map, BC7 against the JPEG scan at 1024x1024 (cvtt as Godot calls it):

   | map | PSNR |
   |---|---|
   | albedo | 39.1-49.1 dB (grass_001 lowest) |
   | roughness | 48.3-65.6 dB |
   | height | 47.4-74.3 dB |
   | normal | 27.6-39.9 dB; 30.0-42.2 with uniform channel weights |

   Normal maps do not take BC7: noisy grass and soil normals lose too much in it (decision 4). Their format in every engine is
   BC5 (two channels, z rebuilt), which first needs every reader of the scans' normals to rebuild z: the ground
   shader reads only .xy, but the same textures go to the snow, mud and sand shaders as globals. The bark scans'
   detail is an encoding (luminance ratio and two slope channels, normal-like data) and stays uncompressed too.
   The forest floor detail is L8 (one byte a texel already).
2. **Neural texture compression: not now.** It is a beta SDK with no shipped title, inference on sample needs
   VK_NV_cooperative_vector and costs a decode per sample (per textured hit in the path tracer, several hits a
   pixel), and the textures it would shrink are under 1 GB on the meadow's card once the scans are BC7. Inference on
   load and on feedback end in BCn, which is what decision 1 gives today. Revisit when a shipped title or a
   cross-vendor cooperative vector extension lands, or when imported 4K-8K material sets dominate the RD memory
   report.
3. **Traced texture streaming: in place for imported textures.** The fork's streamer already takes path tracer
   ray-cone feedback (the Disney talk's design, with the hardware mip instead of a hash table). The scans bypass it;
   bringing them in (load mips on request) is the follow-up if a scene's scans grow past a few hundred MB after BC7.
   Size after BC7 + BC5 (16 Dec): the whole bench ground set at the 2048 cap is about 600 MB on the device (2.4 GB
   before), the river valley's 1024 set 93 MB; the 4090 RD memory report (next-batch-stf-bc7.md) gives the S1 view.
   What bringing them in needs, found 16 Dec: the streamer's feedback is per material and computed from the mesh's
   UV derivatives (scene_forward_clustered.glsl, `uv_dx`/`uv_dy`), but every scan is sampled at its own world-space
   tiling (`tm_<layer>_scale`, hex rotations, triplanar on cliffs and walls), so the reported mip would be wrong per
   scan, and one material holds a dozen scans at different scales. With terrain VT on, the scans are read by the page
   bake at page texel density, not by the screen. So scans need their own feedback: per scan, the finest page texel
   footprint the VT bake asked for this frame (the bake knows the page's texel size and each layer's scale and
   weight), plus the path tracer's ray-cone footprint for faces it reads directly; the CPU footprint report
   (`TextureStreaming` render-thread report, the Berlenga addition) can carry it. Mips would come from the world
   cache's compressed blob saved as a streamed texture (StreamedTexture2D::save_image_to_file, as the HLOD impostors
   do). Build it only if the S1 report shows the scans past a few hundred MB: savings come only from layers absent
   near the camera, since any layer within a few metres needs mip 0.
4. **BC5 for the scans' normal maps (built, 16 Dec).** Every reader of a scan normal uses only .xy (the terrain
   layers' hex tiling `tm_hex`, the snow grain, mud, sand and beach globals in material.cpp and snow_surface_3d.cpp,
   the cliff, stone and cave walls, the path tracer's `rt_ground_scan_axes`), so BC5, whose blue reads 0, needs no
   shader change. `scan_texture_create_normal` compresses with modules/betsy (Godot's GPU encoder, the BC4 search of
   Betsy per channel), world cache stage "scan_bc5". Measured on the 23 ground scans at 2048 against the JPEG scan,
   x and y only (what the readers use), and the angle against the source normal with z rebuilt from x and y:

   | encoder | x/y PSNR | mean angle | 99th percentile angle |
   |---|---|---|---|
   | BC5, betsy (chosen) | 32.7-49.3 dB | 0.42-3.84 deg | 1.5-13.1 deg |
   | BC5, etcpak (CPU fallback of Image::compress) | 30.6-46.2 dB | 0.66-5.06 deg | 2.0-24.4 deg |
   | BC7, cvtt | 27.6-43.6 dB | 0.84-6.53 deg | 3.2-24.8 deg |

   The lowest maps are the noisy grass, moss and forest floor normals in every encoder. etcpak loses 2 dB to betsy, so
   a build without betsy (export templates without betsy_export_templates) keeps the normals uncompressed rather than
   take the weaker encoder. 2048 maps take ~60 ms each on lavapipe. Memory: a quarter of the RGBA8 the device kept.
5. **BC4 for the single channels: not taken (16 Dec, closed by data).** Roughness is read from the green channel by
   TerrainMaterialLayer's API (glTF ORM textures put it there), and BC4 holds only red, so roughness keeps BC7.
   Height is read from red, but BC4 keeps 6-8 dB less of it than BC7 on the 22 ground heights (betsy BC4
   38.1-69.4 dB, BC7 46.2-75.7; grass_001 lowest in both), for half of a byte a texel: about 12 MB on the valley's
   1024 scans, 64 MB on the full 2048 set. Heights drive the height blend between layers, where an error moves the
   edge, and Unreal keeps its height and displacement maps uncompressed (TC_Grayscale, TC_Displacementmap) for that
   reason. Revisit if heights grow past a few hundred MB.
6. **Phones: ASTC 4x4 for the rest, EAC RG11 for the normals (built 22 Dec, issue #604).** Phone GPUs sample no BC:
   Android's Vulkan baseline asks for ETC2/EAC or ASTC, and Apple GPUs take both. Every engine's mobile pipeline uses
   them (Unreal's Android ASTC and ETC2 cooks, Unity's per-platform overrides, Godot's own ETC2/ASTC imports), and ARM's
   ASTC guide puts colour at 4x4 to 6x6 and normals at 4x4 to 5x5 (two-channel, luminance-alpha mode). Measured on five
   CC0 ground sets at 2048 (Poly Haven: forest ground, mud and leaves, grass and rock, coast sand, rocky terrain), one
   x86 core, against the JPEG scan:

   | map | ASTC 4x4 medium | ASTC 5x5 | ASTC 6x6 | EAC RG11 (etcpak) |
   |---|---|---|---|---|
   | colour | 39.5-48.2 dB | 36.0-44.7 | 33.8-42.0 | - |
   | roughness | 54.4-57.1 dB | - | 44.9-49.4 | - |
   | normal x/y, mean / 99th pct angle | 34.5-43.2 dB (LA mode), 0.94-2.88 / 3.4-9.0 deg | 29.7-38.0 | 27.2-35.5 | 35.7-43.9 dB, 0.87-2.59 / 3.1-7.7 deg |

   ASTC 4x4 keeps what BC7 keeps (39.1-49.1 dB on the colour) at the same byte a texel; each step to a larger block
   loses 3 dB, so the scans take 4x4. On normals EAC RG11 beats ASTC 4x4 in its two-channel mode by 0.7 to 1.2 dB, needs
   no swizzle (x and y land in red and green, as BC5's do, so every reader's .xy holds), and encodes in ~0.15 s a map
   against ~15 s for astcenc. The fast ASTC preset saves only 2x on colour for up to 0.9 dB, so scans stay
   at medium.
   Encoders: astcenc and etcpak, built into the Android and iOS templates (`astcenc_export_templates`,
   `etcpak_export_templates`); results go to the world cache, so only the first launch after a scan changes pays.
   `BERLENGA_SCANS_MOBILE_FORMATS=1` takes the phone formats on any device (decompressed at upload where the device
   cannot sample them), for checks in the cloud. Phone load times need a real device.

7. **Impostor atlases (24 Dec).** `PlantGenerator.add_impostors()` kept its atlases as RGBA8: eight of 2048 x 2048 with mips
   for four bamboos, 170 MB, the largest item of the meadow. They now go through `scan_texture_create` (BC7, ASTC 4x4
   on phones), as Hlod3D already compressed its own. 43 MB. The mips are the baked ones, with their coverage. Seven
   culms against the sky, BC7 and ASTC against RGBA8: 42.2 and 41.2 dB at 25 m, 45.6 and 44.6 at 45 m, 50.1 and 49.9
   at 90 m; the outlines are the same to the eye at five times size. The impostor also pointed (`impostor_of`) at the
   flat copy it was baked from when the plant is made of instanced parts, and so kept every leaf of it in vertex
   buffers: it now points at the plant, which is also what the path tracer should draw. The meadow at 1600 x 720 on the
   Mobile renderer: 1,084 to 792 MB of video memory, and mesh vertices, attributes and indices from 222 to 79 MB.

8. **Leaf and moss textures, and bc7f as the run-time BC7 encoder (24 Dec).** `PlantGenerator` bakes each species' leaf
   as three 256 x 256 maps with mips and kept them as RGB8 (RGBA8 on the device), one set per species set: the 22 plant
   sets of a valley with heath, dunes, salt marsh, alpine ground and scree held 1,728 textures, 576 MB, of which about
   a thousand differ. Now each content is made once in the process (a table of its hash, not owning; loaded sets look up
   the same table, as trees' textures do), and compressed: colour in BC7 (ASTC 4x4 on phones), normals in BC5 (EAC RG11),
   and the light a leaf lets through, one tint in shades, in BC1 (ETC2 RGB), half a byte a texel. 69 MB. All plant sets on
   the Mobile renderer, this change alone: 1,176 to 668 MB of video memory. Close-ups of bramble, dandelion, bracken and raspberry leaves
   at 720p: 48.7 to 49.0 dB against uncompressed, moss from 12 cm 41.0 dB, the same to the eye at twice the size.

   The importer's BC7 encoder (cvtt) took 170 ms of one core for each such map. **bc7f** (Geldreich, Basis Universal 2.5,
   January 2026) predicts the best mode of a block from its covariance instead of trying them all. It is now what
   `scan_texture_create` encodes with (thirdparty/bc7f, modules/bc7f); the importer keeps cvtt. One core of the same
   machine, PSNR over RGB and, in brackets, weighted by luminance, which is what cvtt aims for:

   | picture | cvtt | bc7f, analytical | bc7f, every mode family measured (chosen) |
   |---|---|---|---|
   | four leaves, 256 | 97-109 ms, 42.2-51.5 dB (43.0-54.3) | 0.9-1.2 ms, 45.3-53.0 (44.4-53.2) | 11-17 ms, 45.5-54.2 (44.7-54.2) |
   | six prop maps, 1024 | 1.5-2.2 s, 47.7-55.8 dB (50.3-58.7) | 4-15 ms, 49.0-54.7 (49.3-55.0) | 22-130 ms, 49.4-56.8 (49.6-57.1) |
   | impostor colour atlases, 512, with coverage | 71-141 ms, 35.0-36.7 dB, coverage 38.4-40.8 | - | 15-31 ms, 38.2-40.1, coverage 37.6-39.7 |

   The chosen setting leaves out bc7f's free p-bits in mode 6, which can decode an opaque texel to an alpha of 254, for
   up to 1 dB less than the table's last column. It is 120 KB of code, so desktop export templates hold it: until now a
   game exported without `cvtt_export_templates` kept every scan and bake uncompressed. Its normals still need
   `betsy_export_templates`.

   The same encoder now compresses the path tracer's stand-ins for far trees (`_ray_proxy_material`) and Hlod3D's
   atlases; of 589,824 texels with the stand-ins' dithered two-state coverage none changes side. And the stand-ins are
   no longer baked where nothing traces them (`PlantGenerator::wants_ray_proxies()`: the Mobile and Compatibility
   renderers, a device without ray tracing), which a phone paid for on its first launch and kept in memory. All
   plant sets on the Mobile renderer, main of 24 Dec, four cores: grown in 49 s instead of 85, and 487 MB of video memory
   instead of 1,111, both changes together.

   **On phones** the colour goes to ASTC 4x4, and its encoder was the largest cost of a first launch: 23 of the 36 s that
   a woodland floor's plants took to grow with the phone formats, one picture after another on one core. `scan_texture`
   now gives each picture to every thread of the pool (astcenc hands out its blocks itself), and pictures the engine
   bakes take astcenc's quickest search instead of the medium one: 2.5 s of 16. The quickest search gives up 1.0 to
   2.9 dB on leaf maps (49.9-53.9 dB against 52.8-55.3) and 0.5 to 0.8 dB on the far stand-ins' atlases; close-ups of
   the leaves change by 0 to 2.4 dB, at 41 to 51 dB. Scans keep the medium search, on every thread. Basis Universal's
   own quick ASTC packer is six times faster again, but loses 6 dB of the stand-ins' coverage and 4 dB of their normals.

   **Proof of use:** with `--verbose`, `PlantGenerator.make_sets()` walks what the sets' materials hold and prints
   `PLANT_TEXTURES`: how many textures are block compressed and in which format, how many material parameters share
   them, and each one left uncompressed by its parameter's name, with the reason when nothing can be compressed.

## Checks

- Off (`--set=rendering/textures/scans/compress:false`) gives main's frame pixel for pixel.
- BC5 normals (16 Dec, lavapipe, river valley step 1, 960 TAA 64 frames): 54.5 dB whole, 51.8 worst tile against
  uncompressed normals; scans on the device 93 MB against ~170 MB.
- On against off: raster and path traced stills at 100% crops of ground, stones and bark; BC7 of 8-bit JPEG
  scans is expected near 45 dB on the scan itself, below the stills' own noise once lit and filtered.
- First launch logs the compression seconds; second launch reads every scan from the cache.
- 4090: RD_MEMORY_REPORT on valley S1 (raster and PT), compress on and off: textures MB, frame ms (perf_gate).
