### Fixed
- Mesh clusters: hierarchy groups are split into page-sized runs by the page's real layout (32-byte cluster records, 16-byte alignment of each stream), so no group overflows a 128 KB geometry page any more ("Group N needs ... bytes, more than a 131072-byte page").
