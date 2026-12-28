---
title: "Large worlds"
weight: 4
url: "/large-worlds/"
group: "Large worlds"
lead: "Kilometres of ground, plants and rock: streamed round the camera, drawn coarser with distance and edited in the editor."
spec:
  - {k: "Ground", v: "`Landscape3D`"}
  - {k: "Far objects", v: "`HLOD3D`"}
  - {k: "Quality", v: "`rendering/quality/level`"}
  - {k: "Editor", v: "Long builds show their progress"}
open:
  - {img: "large-worlds-coast.jpg", x: 50, alt: "A coastal plain below a mountain ridge, the sea running to the horizon"}
  - {img: "weather-ground-mist.jpg", x: 40, alt: "Mountains above ground mist in low sun"}
  - {img: "terrain-coast-guide.jpg", x: 50, alt: "A bay below a mountain range"}
rows:
  - t: "Streamed ground"
    img: "landscape3d.jpg"
    alt: "A valley drawn by Landscape3D, raster and path traced"
    text: "Far ground draws as a few large tiles, within a pixel of full detail. Heights stream in coarse first."
    set: "`Landscape3D.lod_tree`, `stream_heights`"
    links: [{t: "Open worlds", u: "features/open-worlds/#ground-lod-tree"}]
  - t: "Streamed plants and rock"
    img: "tall-meadow.jpg"
    cut: true
    alt: "A meadow placed in cells round the camera"
    text: "Plants, grass and rocks are placed in cells round the camera on worker threads."
    set: "`VegetationField3D.streaming`"
    links: [{t: "Open worlds", u: "features/open-worlds/#streamed-placement"}]
  - t: "Editor tools"
    img: "editor-sculpt.gif"
    alt: "Sculpting the terrain in the editor"
    text: "Sculpt layers over the generated ground; lakes and rivers settle round them. Turning a layer off restores the ground."
    set: "`TerrainSculptLayer3D`"
    links: [{t: "Level design", u: "features/level-design/#sculpt-layers"}]
  - t: "Coasts and guides"
    img: "terrain-coast-guide.jpg"
    cut: true
    alt: "A bay with beaches below a mountain range"
    text: "Draw a bay, a shore or an island; rivers run into it and beaches form where you set them."
    set: "`TerrainGuide3D`"
    links: [{t: "Terrain", u: "features/terrain/#coast-and-beach-guides"}]
setup:
  - "Add a `Landscape3D` with its source set to the terrain generator."
  - "Turn on `VegetationField3D.streaming`."
  - "Pick a level under `rendering/quality/level`."
share: "large-worlds-coast.jpg"
---
