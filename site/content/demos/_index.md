---
title: "Demos"
description: "Small projects made with Berlenga, to play and take apart."
lead: "Small projects to play and take apart, with their source."
# One entry a demo. Optional: testflight (a public TestFlight link; app, its
# name, shows with it),
# measured (device and frame rate, measured on that device) and layers
# (one view rendered in layers: sky, sea, ship, front).
demos:
  - t: "Ship harbour"
    dir: "ship_harbour"
    app: "Berlenga Mobile Demo: Harbour"
    text: "A ship sails a lap of a small harbour, made for phones. Drag to steer, tap to fire the cannon, or let the autopilot sail."
    cap: "Mobile renderer, captured on a computer."
    layers:
      - {n: "sky", img: "demos/hero-sky.jpg", alt: ""}
      - {n: "ship", img: "demos/hero-ship.webp", alt: "A ship sails past a stone beacon with a fire on top, over curling surf"}
    lap:
      - {t: "Cargo floats", v: "lap-cargo", x: 57, text: "Crates and barrels ride the waves, and a boom of buoys parts at the bow.", u: "features/physics/", l: "Physics", alt: "The ship pushes through floating crates and a boom of buoys"}
      - {t: "Smoke parts", v: "lap-smoke", x: 42, text: "The hull cuts through simulated smoke and drags it along.", u: "features/physics/", l: "Physics", alt: "Purple smoke folds round the ship's hull"}
      - {t: "Stone breaks", v: "lap-tower", x: 62, text: "The tower comes apart where the cannonball lands.", u: "features/physics/", l: "Physics", alt: "A stone tower breaks into pieces beside the ship"}
      - {t: "Cloth tears", v: "lap-sheets", x: 55, text: "Mast and yards rip the drying sheets to ribbons, under the eyes of a giant with strand hair.", u: "features/hair/", l: "Hair", alt: "The mast tears three hanging sheets while a giant with long hair watches"}
      - {t: "Fire lights the surf", v: "lap-beacon", x: 60, text: "Fire and smoke are simulated on top of the beacon, and the swell curls over and breaks on the beach.", u: "features/water/", l: "Water", alt: "The ship passes a burning beacon over curling surf"}
    spec:
      - {k: "Renderer", v: "[Mobile](/mobile/)"}
      - {k: "Runs on", v: "Android, iOS, Windows, Linux and macOS on Apple silicon"}
      - {k: "Shows", v: "[Physics](/features/physics/): cloth, destruction, soft bodies, vehicles, smoke, fire, liquid and sand. [Hair](/features/hair/), and [water](/features/water/) with breaking surf."}
computer:
  - "[Download](/getting-started/#download) the editor."
  - "Get the source code: [Code > Download ZIP](https://github.com/pcanilho/berlenga), or clone it."
  - "In the project manager choose Import, pick the demo's folder under `examples` and press Run."
phone:
  - "Install the export templates for iOS or Android from [Getting started](/getting-started/#download)."
  - "Open the demo in the editor and export it. An iPhone needs a Mac with Xcode and an Apple account."
  - "The demo's README has the steps for an iPhone."
share: "ship-harbour.jpg"
---
