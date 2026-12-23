### Fixed

- Partitioned TLAS: the instance staging buffer leaves room for one partition translation record per partition, so a build that moves the origin of many partitions no longer overruns it and fails.
