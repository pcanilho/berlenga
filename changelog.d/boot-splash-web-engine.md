### Fixed
- Web export: the engine now carries on the page's boot splash (ring or line) instead of skipping its boot image on the Web, and reading `application/boot_splash/show_progress` no longer warns "Property not found" there.
- Compatibility renderer: no "Texture streaming is not supported" warning at every start; it is a verbose line now.
