### Changed

- `Landscape3D`: the search for the ground pages a view needs and the count of the page requests read back from the picture run on a worker thread, and a still camera's search is kept. The landscape's step on the main thread takes about a third of the time at 2560x1440.
