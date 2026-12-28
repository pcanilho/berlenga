### Changed

- Path tracing: walking through planted ground costs the processor less. Places that plants give up in the kept list of traced objects are used again instead of the whole list being written anew, and only the plant jobs that changed are sent to the graphics card.

### Fixed

- The copies of a MultiMesh filled with `set_instance_transform()` have no motion vectors in their first frame. They seemed to come from the MultiMesh's origin.
