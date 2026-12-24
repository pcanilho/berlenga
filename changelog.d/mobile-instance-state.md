### Changed
- Plants and grass on the Mobile renderer: wind, snow and burn are worked out once per plant or blade each frame instead of in every vertex, and grass blades too far or too thin to show are left out before they are drawn (`rendering/gpu_driven/instance_state`, on by default). Phones that allow fewer than 12 storage buffers per shader stage draw as before.
