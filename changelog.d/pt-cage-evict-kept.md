### Fixed

- Path tracing: no crash ("Index p_index is out of bounds") when path tracing goes on after a pause of more than 120 frames with swaying plants that trace their tetrahedral cages. The cages were freed right after the view had chosen to keep the slots that use them.
- Path tracing: no lost device, crash or wrong shadows from swaying plants kept between frames when another plant's tetrahedral cage lands or goes. The kept ones read that cage's old place in the shared tables, and so other cages' BLAS addresses.
