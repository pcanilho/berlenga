### Changed

- Geometry streaming page files (format 2) store each page zstd-compressed when that makes it smaller, decoded by the streaming worker that reads it; existing page files are rebuilt once under new names.
