### Fixed

- Mobile renderer: large static meshes no longer queue cluster builds that nothing collects, which kept a copy of every such mesh's arrays in CPU memory (#608).
