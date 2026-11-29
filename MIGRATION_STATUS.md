# SysV Common V2 migration

Native R2/R4, both byte orders, 512/1024/2048-byte reading and native 1024-byte formatting. Namespace mutation, link operations, sparse indirect-tree allocation and truncation, labels, complete allocation and namespace validation, dense-file defragmentation, and bounded explicit dirty-state allocator recovery are implemented through Common V2. Both hosted and freestanding profiles share the native engine.

Outstanding: historical non-R2/R4 variants, nonstandard placements, formatting with alternate block sizes, full metadata mutation, broad structural repair, independent vintage media and physical BOOT qualification. Exact-revision CI must establish each release. No full-format completion claim.
