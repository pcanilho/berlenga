# DLSS presets as a player setting (13 Dec 2026)

Asked: the Super Resolution preset (model) should be the player's choice, offered in a game's graphics options.

## What the sources say
- DLSS Programming Guide 310.5.0 (NVIDIA, Dec 2025), section 3.12 and revision history: presets L and M added in
  310.5.0. K is the default for DLAA, Quality and Balanced, M for Performance, L for Ultra Performance. J is close to
  K (a little less ghosting, more flicker). F is to be deprecated; A-E were removed in 310.4; G, H, I, N, O revert to
  the default. Cost at 1080p output: RTX 4090 K 0.38 / L 0.59 / M 0.41 ms; RTX 3080 Ti K 0.65 / L 1.67 / M 1.19 ms.
- NVIDIA GeForce news, "DLSS 4.5" (Jan 2026): M is tuned for Performance, L for 4K Ultra Performance; both run at
  any mode. RTX 20/30 lack FP8, so M and L cost more there and K may be the better pick.
- Unity 6.6 `NVIDIA.DLSSPreset`: exposes Default, F, J, K, L, M per quality mode.
- No NVIDIA UI guideline for preset selection exists yet (NVIDIA developer forum thread "DLSS 4.5 UI Guidelines").
- Streamline sl.dlss `dlssBeginEvent` (NVIDIA-RTX/Streamline main): compares mode, output size and all five presets
  of `DLSSOptions` with the last ones and, when any changed, releases the NGX feature (deferred three frames) and
  creates a new one. So setting a new preset at runtime applies on the next evaluate; no `slFreeResources` needed.
- Ray Reconstruction (sl_dlss_d.h): Streamline 2.10 runs D and E; 2.14.16 adds F, "latest and default transformer
  model" (D and E stay). DLSS 4.5's
  Super Resolution model is not used under Ray Reconstruction.

## What the engine does
- `rendering/streamline/dlss_preset`: `?` (NVIDIA's pick per mode), F, J, K, L, M.
  `rendering/streamline/dlss_ray_reconstruction_preset`: `?`, D, E, F (F needs Streamline 2.14, PR 492).
- `Streamline.set_parameter(STREAMLINE_PARAM_DLSS_PRESET / _RR_PRESET, "M")` changes it while running; other letters
  print a warning and keep the current preset. `Streamline.get_super_resolution_state()` gives `preset` and
  `ray_reconstruction_preset` for an options menu.
- Default stays `?`: NVIDIA's per-mode pick is already K/M/L on a 310.5 runtime. The PC crops (K vs M at 0.5,
  K vs L at 0.333, meadow and valley) decide whether the engine should ship another default.
