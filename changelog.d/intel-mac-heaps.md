### Fixed
- Intel Macs: the Mobile renderer no longer hangs the graphics card, and its shadows and ambient occlusion are right. MoltenVK's Metal heaps and argument buffers are off there. Set `MVK_CONFIG_USE_MTLHEAP=1` or `MVK_CONFIG_USE_METAL_ARGUMENT_BUFFERS=1` to turn them back on.
