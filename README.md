# Filesystem-SysV

Native Common V2 System V Release 2 and Release 4 provider, supporting little- and big-endian clean media with 512/1024/2048-byte filesystem blocks. Hosted and import-free firmware builds share the native engine.

Hosted implementation provides native 1024-byte-block formatting in all four release/endian variants, file and directory creation, sparse writes, truncation, removal, rename, hardlinks, symlinks, labels, sync, ownership and namespace checks, whole-volume allocation maps and dense-file defragmentation through direct and single/double/triple indirect trees.

The allocator implements the historical stacked free-list layout. Mutations stage changes in memory, publish a durable dirty superblock before storage updates, and require ownership and namespace verification before publishing the clean state. Explicit repair can rebuild the allocator after an interruption when all inode and directory relationships are independently valid. Conflicting ownership, damaged namespace and ambiguous geometry are refused rather than guessed.

Outstanding: Xenix, Coherent, V7, SCO EAFS and nonstandard superblock placements; independent vintage-media qualification, formatting at 512/2048 bytes, full metadata mutation, broader damaged-namespace recovery, and physical BOOT qualification. Refer to exact-revision CI. No external formatter or kernel filesystem is used by the provider.

[Manual](docs/SysV.pdf) · [Technical reference](docs/SysV-TECHNICAL-REFERENCE.md) · [Migration status](MIGRATION_STATUS.md)
