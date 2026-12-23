### Added
- DLSS Frame Generation: `rendering/streamline/frame_generation_driver_profile` (on) gives the running executable its own NVIDIA driver profile, with the driver's Smooth Motion off, so that settings made for all programs do not keep generated frames from showing. It covers the editor's executable and exported games. The global settings, and any setting the user made for the program, are left alone (#696).
- A warning, with the reason when the driver settings show one, when frame generation runs and its frames are not shown. `Streamline.get_frame_generation_state()` reports the driver profile, Smooth Motion and missing frames (#696).

### Fixed
- Compatibility renderer on Windows: its NVIDIA settings go to the driver profile that applies to the executable, instead of one found by the project's name (#696).
