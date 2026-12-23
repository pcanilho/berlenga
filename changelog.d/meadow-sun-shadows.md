### Added

- Sun shadows: the far cascades kept for a second frame also leave out the GPU-culled plants whose shadows the camera can't see (`rendering/lights_and_shadows/directional_shadow/cull_hidden_casters_kept_cascades`, on by default).

### Changed

- Generated trees and shrubs: their far meshes, near leaves and buds carry shadow-only detail levels, so sun shadows draw them only as finely as the shadow map can hold. The plant cache is rebuilt once.
