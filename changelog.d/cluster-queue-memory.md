### Changed
- Mobile renderer: meshes waiting for their clusters or their detail files no longer hold hundreds of megabytes of copies while a scene loads or grows; they are read back from graphics memory when their turn comes.
