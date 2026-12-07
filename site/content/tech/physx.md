---
title: "PhysX and fire"
weight: 6
url: "/tech/physx/"
area: {t: "PhysX and characters", u: "physx/"}
lead: "NVIDIA PhysX 5 in the editor: bodies, vehicles, cloth and destruction, with Flow smoke and fire that spreads through a living landscape."
hero:
  img: "physx-campfire.jpg"
  alt: "A campfire at night lighting a ring of stones"
  cap: "A Flow campfire lighting its ring of stones."
how:
  - "Pick PhysX as the 3D physics engine and Godot's own bodies run on PhysX 5. Vehicles, cloth and Blast destruction come as nodes."
  - "NVIDIA Flow simulates smoke and fire on a sparse grid round the emitters. In raster the gas takes sky, sun and ground light and shades itself; under path tracing it is traced as a medium."
  - "Gas pushes bodies and cloth, and cloth stirs the gas back. A burning emitter lights its surroundings with a flickering, soft-shadowed light and throws embers."
  - "Fire spreads through grass and litter at Rothermel's rate, faster downwind and uphill, as the weather dries or wets the fuel. It climbs into crowns, throws embers ahead of the front and burns props and buildings."
settings:
  - {k: "Engine", v: "Physics Engine: PhysX"}
  - {k: "Nodes", v: "`PhysXVehicle3D`, `PhysXCloth3D`, `PhysXDestructible3D`"}
  - {k: "Gas", v: "`PhysXFlow3D`"}
  - {k: "Fire", v: "`PhysXFireSpread3D`"}
  - {k: "Path traced", v: "`simulated_gas`"}
sources:
  - "NVIDIA, PhysX 5 SDK, Flow and Blast"
  - "Macklin, Müller, Chentanez, *XPBD: Position-Based Simulation of Compliant Constrained Dynamics*, MIG 2016"
  - "Rothermel, *A Mathematical Model for Predicting Fire Spread in Wildland Fuels*, USDA Forest Service Research Paper INT-115, 1972"
  - "Van Wagner, *Conditions for the Start and Spread of Crown Fire*, Canadian Journal of Forest Research 7, 1977"
  - "Cetegen, Ahmed, *Experiments on the Periodic Instability of Buoyant Plumes and Pool Fires*, Combustion and Flame 93, 1993"
  - "Heskestad, *Luminous Heights of Turbulent Diffusion Flames*, Fire Safety Journal 5, 1983"
links:
  - {t: "Physics", u: "features/physics/"}
---
