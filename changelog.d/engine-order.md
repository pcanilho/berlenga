### Changed
- The render graph orders the independent commands of each level so a frame changes between copy, draw and compute work as few times as it can, chosen over the whole frame. On NVIDIA GPUs before Blackwell each change is a wait for idle. Frames are unchanged. Setting `rendering/rendering_device/engine_order` (on); `RD_GRAPH_STATS=1` prints the changes per frame.
- The boot splash's live mark stops rendering once its light sweep ends; its last frame stays for the crossfade.
