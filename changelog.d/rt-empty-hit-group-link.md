### Fixed

- Path tracing: empty hit groups (pending slots, the sentinel) are no longer built as shaderless pipeline libraries (VUID-VkRayTracingPipelineCreateInfoKHR-pLibraryInfo-07999); they are the linked pipeline's own groups, with group handles remapped to the same order.
