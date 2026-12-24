### Fixed

- RenderingDevice: large asynchronous downloads (`buffer_get_data_async`, `texture_get_data_async`) land in the arrays earlier ones left, once nobody else holds them. A callback that kept its array made the next download copy it whole first, and every one took and freed its memory anew. New performance counters `downloads_large` and `downloads_reused`.
