### Fixed
- Compatibility renderer: `WeatherSkyMaterial` draws its sky and clouds. Its shader did not compile there.
- Compatibility renderer: a sky shader's half and quarter resolution passes (`use_half_res_pass`, `use_quarter_res_pass`) are drawn, for the screen and for the radiance map. `HALF_RES_COLOR` and `QUARTER_RES_COLOR` read black before. With several views (XR) they still do.
- Compatibility renderer: a sky shader's own functions can read `AT_CUBEMAP_PASS`, `AT_HALF_RES_PASS` and `AT_QUARTER_RES_PASS`.
