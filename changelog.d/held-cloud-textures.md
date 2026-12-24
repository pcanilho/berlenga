### Fixed
- Stopping running weather (WeatherMap3D `time_scale` 0) no longer fills the sky with false clouds for a moment, nor squares of them under the reprojection (#1103).
- The clouds' cell table is baked for the frame that reads it also when the weather updates; the sky worked every cell out itself in those frames (#1103).
