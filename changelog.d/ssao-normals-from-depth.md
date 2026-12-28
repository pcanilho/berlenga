### Changed
- Forward+: a view that needs normals for nothing but ambient occlusion rebuilds them from its depth, so no material runs a second time for them (`rendering/forward_clustered/ssao_normals_from_depth`, on).
