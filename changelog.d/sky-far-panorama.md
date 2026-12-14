### Added
- Sky far-cloud panorama: far cumulus past `cloud_far_split` is drawn into a cylindrical horizon band a column strip per frame on async compute, shared by the screen and reflection passes, which march only the near part and merge the far clouds with parallax correction (rendering/environment/sky/far_panorama, off; far_panorama_size, far_panorama_elevation, far_panorama_frames).
