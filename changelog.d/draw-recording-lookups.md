### Changed
- Recording a draw no longer looks up the state of vertex buffers that nothing writes, nor of uniform sets its draw list has bound before, which saves processor time in scenes with many draws.
