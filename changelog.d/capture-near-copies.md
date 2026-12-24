### Changed

- Path tracing: in a field of swaying plants only the plants nearest to the camera are reshaped leaf by leaf, all of them every frame; the rest of their group follows tetrahedral cages. Before, a whole group was reshaped when one of its plants was near, too much for a frame, so the near plants moved in steps. A plant eases from one to the other over 0.3 s. New setting `rendering/pathtracing/vertex_capture_triangle_budget`.
