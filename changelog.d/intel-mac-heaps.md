### Fixed
- Intel Macs: MoltenVK no longer places buffers in Metal heaps, where Intel graphics cards could read another buffer's memory. Set `MVK_CONFIG_USE_MTLHEAP=1` to turn the heaps back on.
