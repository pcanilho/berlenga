### Added
- Path traced rays steer streamed geometry: closest hits report the groups they hit and their ray cone width, those groups stay resident, and copies only bounces reach load the detail those rays resolve, as NVIDIA's hit-based streaming does (`rendering/streaming/hit_streaming`, off until a 4090 A/B; devices with cluster acceleration structures).
