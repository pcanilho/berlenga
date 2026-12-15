### Added

- `rendering/streaming/quantized_positions` (off): streamed geometry pages store positions on one fixed grid per mesh (at most 0.015 mm error), bit-packed per cluster, so the geometry pool holds more.
- With `rendering/streaming/gpu_page_clas_records` on, quantized pages are decoded for their cluster builds on the GPU, in the record pass.
