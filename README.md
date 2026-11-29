# Filesystem-SysV

## Conventional System V implementation completion

**Implementation complete — testing pending.** The completion scope is conventional System V Release 2 and Release 4 S5, 512-, 1024- and 2048-byte blocks and supported native byte orders, through the independent Common V2 provider and its freestanding reader. Native formatting, namespace and file mutation, sparse allocation, hardlinks, symbolic links where supported, metadata, allocation and relocation, checking and unambiguous repair are implemented. Destination-replacing rename is already implemented and was verified on main; directory creation and cross-parent directory moves now enforce the same conventional 126-link interoperability limit as hardlink creation. Existing compatible directory replacement at the limit remains permitted because it does not add a net parent reference.

Existing historical derivative implementations are retained unchanged. ISC S5L, SCO intent/transaction logging, additional proprietary formats, additional optimisation and independent qualification do not define completion of conventional System V. The previous release's documented qualification limits remain valid for that immutable release. No new release is asserted by this record.


**Version 1.0.0 — supported native Common V2 profiles.** See the final qualification section for exact scope and limits.

Native Common V2 provider for System V Release 2 and Release 4, little/big endian, with 512/1024/2048-byte blocks. Includes historical V7 LE/PDP, Coherent PDP and 1024-byte-block Xenix LE/BE layouts, plus recognized System V track-prefix layouts and pre-signature PDP System V with the original device-information fields.

Hosted operations include native formatting, file and directory creation, sparse writes, truncation, removal, rename, hardlinks, symlinks, native mode/owner/group and seconds-resolution times, labels, sync, ownership and namespace checks, allocation maps and sparse-aware file and whole-volume relocation using direct through triple-indirect trees, special inode creation and metadata, and allocated-block scrub. Mutations use the native stacked free list and native active-superblock publication, accepting the historical R4 active states as well as the prior zero dirty marker. Explicit recovery reconstructs the allocator even on a clean-marked volume and corrects positive inode link counts when the independently validated ownership and namespace graph proves their values; a native bad-block marker is never cleared as an allocator-only repair. The freestanding reader uses the same engine.

Format selectors 1–4 use 1024-byte System V blocks, 5–8 use 512, 9–12 use 2048, 13/14 use V7 LE/PDP, 15 Coherent, 16/17 Xenix LE/BE. Selector 18 is SCO ES51K with extended names up to 255 bytes. Selector 19 is pre-signature PDP System V (512 bytes), requiring an explicit Common V2 host option: format ID `sysv`, options bytes `pdp-s5-stateless` (16 bytes, no terminating NUL). Probe IDs 1–11 cover classic/extended layouts, 12–15 identify AFS/EAFS layouts, and 16 identifies pre-signature PDP System V. Native fixtures cover all twenty-nine formatting selectors and documented track prefixes. No external formatter or kernel filesystem is used in production.

Independent V7 PDP media exchange is tested bidirectionally against the original Unix code adapted by retro-fuse, pinned to commit fcbc8e99475c176643c891220aceb8d236690868. The oracle is test-only and is never linked into the provider. Native recovery fixtures cover clean free-list corruption, interruption during repair, reference-count reconstruction reconnection of independently owned disconnected regular files (using lost+found when available), and rejection of duplicate names and ambiguous directory graphs. Archived original PDP System V and Xenix floppy images are checked, read, modified on disposable copies, remounted and checked again.

Scope limits: AFS/EAFS single-map unlogged 1KiB LE media support native allocation and mutation. Logged media remain read-only, and unverified bitmap geometries retain unknown allocation ranges and refuse mutation. ISC long-name layouts, other Xenix block layouts, independent historical media qualification for remaining profiles, recovery of ambiguous directory damage, and physical BOOT qualification remain outstanding. Refer to exact-revision CI.

[Manual](docs/SysV.pdf) · [Technical reference](docs/SysV-TECHNICAL-REFERENCE.md) · [Migration status](MIGRATION_STATUS.md)

Development profile: selector 20 / probe 17 implements the big-endian 512-byte Tandy 68000 Xenix 3.x System III-derived superblock, following the historical header comparison at https://github.com/jaylogue/retro-fuse/wiki/Xenix-Filesystem-Comparison . The full native mutation suite exercises it; independent archived Tandy media qualification remains required. Other early Xenix variants are not implied.

Development selectors 21/22 (probe 18/19) implement the early V7-derived Altos/TRS-Xenix 512-byte little/big-endian layout, preserving its separate clean byte. Select explicitly via Common V2 options `sysv` / `xenix-v7-le` or `xenix-v7-be` (11 bytes). Original media qualification is outstanding; no signatureless write guessing is introduced.

ES51K formatting selectors 23–27 add 512-byte LE/BE, 1024-byte BE and 2048-byte LE/BE variants. Selector 18 remains 1024-byte LE. These are the classic free-list extended-name formats, not AFS/EAFS bitmap formats.

Development selectors 28/29 implement unlogged AFS/EAFS 1KiB little-endian single-map geometry (16-zone clusters, one list and bitmap block). Original OpenServer EAFS media independently establishes first-data-zone-relative bit indexing and a complete 515-zone free census. The production reader validates map and inode ownership; logged original volumes are read-only. Native formatter, mutations and bounded repair are implemented for the single-map unlogged profile; other bitmap geometries and transaction-log writes remain unsupported. Exact-revision CI must establish the new tests.

Development support now decodes multiple bitmap zones referenced by a single 1KiB list, requiring unique block references, exact free totals, zero reserved or trailing free bits, and a complete independent inode ownership census. The byte-authored two-map fixture does not establish original multi-map interoperability; unlogged single-list mutation and formatting use the same page-indexed encoding; multi-list layouts and logged mutation remain refused. The new multi-map implementation is qualified by structural fixtures, not independent original multi-map media.

Multi-list development extends the same bounded pointer-list representation to the complete 24-bit zone-address range, reserving all list/map blocks with a constant-time bitmap. Sparse-device tests exercise a two-list, 257-map volume over 2 GiB, exact tail bits, native writes and duplicate-list rejection. Original multi-list interoperability remains unqualified; the extension is based on the proven single-list structure, not an independently produced multi-list image.

AFS/EAFS selectors 28/29 now accept the documented native cluster-size choices using Common V2 options `sysv` / `sco-cluster=1`, `2`, `4`, `8`, or `16` (the full string, without NUL). Default 16 is preserved. Allocation prefers the preceding file block's cluster and then nearby clusters; metadata and bitmap ownership remain per block.

Classic SCO S51K/ES51K log-bearing media now refuse writable mounts and allocator recovery when recognized log metadata is present. This is protective detection, not log replay. Literal UNIX backslash filenames are supported through Common V2.

## Version 1.0.0 — stable qualification scope

This version promotes the independent Common V2 provider within its documented supported profiles; it is not a claim of universal historical-format support. Version 0.5.0 remains available as a rollback reference.

Operation-local inode and directory block cursors, geometry-sized staged changes, and preservation of unchanged free stacks or bitmaps. Explicit recovery always reconstructs the allocator. Full pre- and post-mutation ownership and namespace checks remain mandatory.

Directory lookup host reads: 44 -> 3. Existing-file overwrite: 434 -> 30 host reads; 6 -> 4 host writes. These are identical-fixture measurements rather than physical storage or universal performance guarantees. Earlier qualification [run 46254231587](https://github.com/Infiltrator-Projects/Filesystem-SysV/actions/runs/46254231587) established 200,000 seeded model operations, eight independent concurrently mounted volumes (16,000 operations), 512- and 4096-byte host sectors and independent native-media exchange. The final branch and merged revision must independently pass all executable release gates.

The superseded monolithic provider harness is removed. The fresh qualify_sysv.c model, independent byte-authored firmware fixture, recovery and relocation checks are the primary qualification; original V7, archived historical disks and SCO bitmap structural oracles remain separate specialized gates.

29 native format selectors, R2/R4, V7, Coherent, Xenix, ES51K, and the supported unlogged AFS/EAFS bitmap profiles. Logged-volume mutation, ISC S5L long names, additional unqualified historical variants, physical UEFI execution and ambiguous damage repair are not included in the stable scope. Original multi-list bitmap compatibility is not independently established.

The published assets must be the generic amd64 DEB and native source-first RUN only, generated by the exact-revision release workflow. No kernel VFS/FUSE or external formatters participate in production operations.

Native rename now replaces an existing compatible destination in a single staged namespace transaction, preserving other hardlinks and reclaiming last-link allocation. Empty directory replacement updates parent link counts and rejects nonempty targets, type conflicts and cycles. The 1.0.0 published assets remain immutable; this change is on main.

## Post-1.0.0 native ISC S5L implementation

Main adds selectors 30, 31 and 32 for little-endian S5L 512-, 1024- and 2048-byte blocks, respectively, with probe ID 20 and the original superblock block types 0x10, 0x20 and 0x30. The original Interactive UNIX 4.1.1 s5dir.h and recovered s5l_direnter, s5l_lookup and s5l_dirrewrite routines establish 16-byte records, fourteen name bytes per record, continuation inode 0xfffe, and the actual inode in the last record. Short names use ordinary records. Names through 512 bytes are supported; SCO's 0xffff marker and 255-byte limit remain separate. The shared native mutation engine covers creation, replacement rename, hardlinks, removal and recovery; the freestanding reader shares the same decoder. The 1KiB driver is the original implementation evidence; the other two block sizes follow the original header declarations and the existing R4 geometry engine. Original-media exchange and ISC-specific dumped-bitmap recovery are not yet established. SCO logged-volume replay remains unimplemented. No proprietary driver code or external utility is linked or executed by the production provider. Exact revision CI, not the immutable 1.0.0 release, qualifies this development change.
