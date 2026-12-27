---
title: "Ship harbour"
description: "A ship sails a lap of a small harbour, made for phones. A Berlenga demo for the Mobile renderer."
lead: "A lap of a small harbour, made for phones."
renderer: "Mobile"
group: "mobile"
dir: "ship_harbour"
text: "Drag to steer, tap to fire the cannon, or let the autopilot sail."
cap: "Pictures and clips: Mobile renderer, captured on a computer."
# Optional: testflight (a public TestFlight link; app, its name, shows with it)
# and measured (device and frame rate, measured on that device).
app: "Berlenga Mobile Demo: Harbour"
# The opening: media/demos/<open>-{sky.jpg,wide.webp,tall.webp,wide.mp4,...}
open: {name: "harbour", alt: "A ship rides at anchor by a stone beacon with a fire on top"}
lap:
  - {t: "Cargo floats", v: "lap-cargo", x: 57, text: "Crates and barrels ride the waves, and a boom of buoys parts at the bow.", u: "features/physics/", l: "Physics", alt: "The ship pushes through floating crates and a boom of buoys"}
  - {t: "Smoke parts", v: "lap-smoke", x: 42, text: "The hull cuts through simulated smoke and drags it along.", u: "features/physics/", l: "Physics", alt: "Purple smoke folds round the ship's hull"}
  - {t: "Stone breaks", v: "lap-tower", x: 62, text: "The tower comes apart where the cannonball lands.", u: "features/physics/", l: "Physics", alt: "A stone tower breaks into pieces beside the ship"}
  - {t: "Cloth tears", v: "lap-sheets", x: 55, text: "Mast and yards rip the drying sheets to ribbons, under the eyes of a giant with strand hair.", u: "features/hair/", l: "Hair", alt: "The mast tears three hanging sheets while a giant with long hair watches"}
  - {t: "Fire lights the surf", v: "lap-beacon", x: 60, text: "Fire and smoke are simulated on top of the beacon, and the swell curls over and breaks on the beach.", u: "features/water/", l: "Water", alt: "The ship passes a burning beacon over curling surf"}
spec:
  - {k: "Renderer", v: "[Mobile](/mobile/)"}
  - {k: "Needs", v: "Berlenga 0.1 or later"}
  - {k: "Runs on", v: "Android, iOS, Windows, Linux and macOS on Apple silicon"}
  - {k: "Shows", v: "[Physics](/features/physics/): cloth, destruction, soft bodies, vehicles, smoke, fire, liquid and sand. [Hair](/features/hair/), and [water](/features/water/) with breaking surf."}
# The steps show once this version is out.
needs: "v0.1.0"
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
