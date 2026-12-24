### Fixed

- A sky drawn with half or quarter resolution passes (`WeatherSkyMaterial` and any sky shader with them) lies behind the environment's fog once, no longer once per pass. With weather haze on Forward+, the sky toward the sun was up to 1.5 times too bright and the haze over it three times too thick; it now agrees with Mobile.
