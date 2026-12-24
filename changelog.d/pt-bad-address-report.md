### Added
- Lost devices: where the driver reports the address a shader read, the error names the buffer that holds it, the buffer that held it before it was freed, or the nearest ones (all but release templates).
- `BERLENGA_PT_CHECK_ADDRESSES=1` checks every buffer address the path tracer's hits can read against the live buffers, each frame, and prints `RT_BAD_ADDRESS` for each one that is wrong (all but release templates).
