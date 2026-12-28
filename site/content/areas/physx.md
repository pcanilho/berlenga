---
title: "PhysX"
weight: 5
url: "/physx/"
group: "PhysX and characters"
lead: "PhysX 5, Flow and Blast as Godot nodes: fire, smoke, fluids, cloth, breaking objects and strand hair."
spec:
  - {k: "Libraries", v: "PhysX 5, Flow, Blast"}
  - {k: "Platforms", v: "Windows and Linux; on the CPU on macOS, Android and iOS"}
  - {k: "Weather", v: "Wind, rain and wetness reach every node"}
  - {k: "When absent", v: "Godot Physics or Jolt as usual"}
open:
  - {img: "physx-campfire.jpg", x: 50, alt: "A campfire at night"}
  - {img: "demos/harbour-panel.jpg", video: "demos/harbour-panel.mp4", x: 50, alt: "A ship by a stone beacon with a fire on top"}
  - {img: "physx-fluid-pour.jpg", x: 55, alt: "Water pouring from a spout into a wooden bucket"}
rows:
  - t: "Spreading fire"
    img: "physx-campfire.jpg"
    cut: true
    alt: "A campfire at night"
    text: "Grass and leaf litter catch and burn, faster downwind and uphill, and wet fuel or water stops them."
    set: "`PhysXFireSpread3D`"
    links: [{t: "Physics", u: "features/physics/#spreading-fire"}]
  - t: "Lit smoke"
    img: "physx-smoke-shadow.jpg"
    alt: "Smoke without and with shadows"
    text: "Smoke takes sky and sun light and casts shadows on the scene."
    set: "`PhysXFlow3D.cast_shadows`"
    links: [{t: "Physics", u: "features/physics/#lit-smoke-in-raster"}]
  - t: "Clear water as particles"
    img: "physx-fluid-pour.jpg"
    cut: true
    alt: "Water poured into a bucket"
    text: "Particle fluids draw as clear water on a real surface that casts shadows and is path traced."
    set: "`PhysXParticleFluid3D.render_mode`"
    links: [{t: "Physics", u: "features/physics/#particle-fluid-surface"}]
  - t: "Cloth tearing"
    img: "cloth-tearing.gif"
    alt: "Cloth tearing"
    text: "Overstretched edges split and the rip runs."
    set: "`PhysXCloth3D.tear_factor`"
    links: [{t: "Physics", u: "features/physics/#cloth-tearing"}]
  - t: "Strand hair"
    img: "hair-sim.gif"
    alt: "Strand hair blown by gusting wind"
    text: "Simulated strands with gusting wind and collision."
    set: "`PhysXHair3D`"
    links: [{t: "Hair", u: "features/hair/#moving-strand-hair"}]
setup:
  - "Use the Windows or Linux editor; PhysX ships with it."
  - "Add a PhysX node, such as `PhysXFireSpread3D` or `PhysXCloth3D`."
  - "Export with the Berlenga export templates, which include the PhysX libraries."
---
