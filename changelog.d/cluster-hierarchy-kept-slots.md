### Fixed

- Path tracing: a mesh whose cluster hierarchy finishes building after its instances got persistent slots traces the
  hierarchy's levels (and its streamed pages) from then on. Before, still instances kept tracing full detail.
