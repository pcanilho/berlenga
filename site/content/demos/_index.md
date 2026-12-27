---
title: "Demos"
description: "Scenes made with Berlenga, by renderer: path traced, Forward+ and Mobile."
lead: "Scenes by renderer. More follow."
# One group a renderer, in the order of the opening's panels. Only what can be
# played or watched today. play: true when it comes as a project; with poster
# and clip, or img. Each demo that has a page of its own sits beside this file.
groups:
  - n: "Path traced"
    id: "path-traced"
    on: "Windows and Linux, on a GPU with hardware ray tracing"
    demos:
      - {t: "Bamboo meadow", tag: "Picture", img: "media/home-bamboo.jpg", x: 38, alt: "Bamboo stems and meadow grass bending in the wind against a stormy evening sky", text: "Bamboo and grass in a gusting wind under a storm sky.", u: "features/vegetation/#ready-made-setups", l: "Vegetation"}
  - n: "Forward+"
    id: "forward"
    on: "Windows, Linux and macOS"
    demos:
      - {t: "Generated valley", tag: "Clip", img: "media/home-loop.jpg", clip: "media/home-loop.mp4", x: 50, alt: "A mountain range above a valley of grassland and trees, with clouds drifting over it", text: "Mountains, trees and grass grown from rules, under a moving sky.", u: "terrain-rock-and-plants/", l: "Terrain, rock and plants"}
  - n: "Mobile"
    id: "mobile"
    on: "Android and iOS, and on computers"
    demos:
      - {t: "Ship harbour", play: true, tag: "Project", img: "media/demos/harbour-panel.jpg", clip: "media/demos/harbour-panel.mp4", x: 50, alt: "A ship rides at anchor by a stone beacon with a fire on top", text: "Sail a lap past breaking stone, tearing cloth, smoke, fire and surf.", u: "demos/ship-harbour/", l: "Open the demo"}
share: "ship-harbour.jpg"
---
