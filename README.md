# Filesystem-SysV

Native Common V2 provider for System V Release 2 and Release 4, little/big endian, with 512/1024/2048-byte blocks. Includes historical V7 LE/PDP, Coherent PDP and 1024-byte-block Xenix LE/BE layouts, plus recognized System V track-prefix layouts.

Hosted operations include native formatting, file and directory creation, sparse writes, truncation, removal, rename, hardlinks, symlinks, native mode/owner/group and seconds-resolution times, labels, sync, ownership and namespace checks, allocation maps and sparse-aware file and whole-volume relocation using direct through triple-indirect trees, special inode creation and metadata, and allocated-block scrub. Mutations use the native stacked free list and native active-superblock publication, accepting the historical R4 active states as well as the prior zero dirty marker. Explicit recovery reconstructs the allocator even on a clean-marked volume and corrects positive inode link counts when the independently validated ownership and namespace graph proves their values; a native bad-block marker is never cleared as an allocator-only repair. The freestanding reader uses the same engine.

Format selectors 1–4 use 1024-byte System V blocks, 5–8 use 512, 9–12 use 2048, 13/14 use V7 LE/PDP, 15 Coherent, 16/17 Xenix LE/BE. Selector 18 is SCO ES51K with extended names up to 255 bytes. Probe identities are 1–10; actual block size comes from the mounted volume. Native fixtures cover all eighteen formatting selectors and documented track prefixes. No external formatter or kernel filesystem is used in production.

Independent V7 PDP media exchange is tested bidirectionally against the original Unix code adapted by retro-fuse, pinned to commit fcbc8e99475c176643c891220aceb8d236690868. The oracle is test-only and is never linked into the provider. Native recovery fixtures cover clean free-list corruption, interruption during repair, reference-count reconstruction and rejection of duplicate names and unreachable objects.

Scope limits: independent historical media qualification for the other profiles, SCO AFS/EAFS bitmap allocation and ISC long-name layouts, other Xenix block layouts, recovery of ambiguous namespace damage, and physical BOOT qualification. Refer to exact-revision CI.

[Manual](docs/SysV.pdf) · [Technical reference](docs/SysV-TECHNICAL-REFERENCE.md) · [Migration status](MIGRATION_STATUS.md)
