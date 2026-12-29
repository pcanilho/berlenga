### Changed
- VegetationField3D: when the wind's bound changes, the streamed plant cells take their new one 256 a step and no longer all in one frame, and plants that leave the stream go within half of `stream_budget_msec`, the rest in the next steps. New performance counter `plant_kinds_left_in`.
- TreeGenerator: the worker that grows a close-up tree also works out how far it can sway. Before, the frame that first drew it read the whole mesh back from the GPU. New performance counter `plant_sway_read_back`: meshes still read back for this.
