### Added
- PhysXFlow3D: where the GPU can't run Flow (some phones, the Compatibility renderer), smoke, dust, steam and fire are drawn as puffs moved on the CPU instead of not at all. `physics/physx_3d/flow/simulation` picks (Auto, Flow, Puffs), `max_puffs` caps them.
### Fixed
- SmokeMaterial3D: distance fog and a faint mirrored sky were added over the clear part of every card.
