### Fixed
- Compute shaders no longer hang the graphics card in a macOS virtual machine on an Intel Mac. Its virtual card gives Apple as its vendor, so it missed the memory barriers that Intel and AMD Macs get.
