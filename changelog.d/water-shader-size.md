### Performance
- PhysXWaterSurface3D: the water's shader compiles the normal and foam per vertex only with `normal_mode` Per Vertex, and works out the foam against rocks and bodies once per pixel instead of twice. PhysXWaterSurface3D and PhysXRiver3D hold one copy of the foam's pattern for both phases of the current. Smaller shaders in both renderers, the same picture.
- PhysXWaterSurface3D: in Forward+ a sea over generated ground and a lake beside it share one shader instead of building two almost equal ones.
