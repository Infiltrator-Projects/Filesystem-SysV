# System V R4 Common V2 migration

> **Current repository boundary — System V Release 4 (S5).** This repository retains the pre-separation combined engine pending extraction. Its intended scope is R4 and the assigned SCO/ISC native variants (including AFS/EAFS and long-name extensions); their existing implementation limits remain applicable. R2, pre-signature PDP-11 System V, UNIX V7, COHERENT, XENIX System V, Tandy 68000 XENIX and V7-derived XENIX now have separate repository targets. Block size and byte order remain native modes. Neither the old combined release nor its completion record establishes completion of the separated R4 provider. Its existing `sysv` identity, `SYSV.so` and installation references are historical/current combined-build names pending code and package migration; no renamed binary or new release is claimed.

## Historical combined-provider implementation completion

**Historical combined-provider record: implementation complete within its then-defined conventional scope — testing pending.** The completion scope is conventional System V Release 2 and Release 4 S5, 512-, 1024- and 2048-byte blocks and supported native byte orders, through the independent Common V2 provider and its freestanding reader. Native formatting, namespace and file mutation, sparse allocation, hardlinks, symbolic links where supported, metadata, allocation and relocation, checking and unambiguous repair are implemented. Destination-replacing rename is already implemented and was verified on main; directory creation and cross-parent directory moves now enforce the same conventional 126-link interoperability limit as hardlink creation. Existing compatible directory replacement at the limit remains permitted because it does not add a net parent reference.

Existing historical derivative implementations are retained unchanged. ISC S5L, SCO intent/transaction logging, additional proprietary formats, additional optimisation and independent qualification do not define completion of conventional System V. The previous release's documented qualification limits remain valid for that immutable release. No new release is asserted by this record.


Implemented System V R2/R4 with both byte orders and all three block sizes, native V7 LE/PDP, Coherent PDP, 1KiB Xenix LE/BE, recognized System V track prefixes, native namespace/data/metadata mutation, link operations, sparse indirect allocation and truncation, labels, allocation ownership/namespace validation, sparse-aware file and whole-volume defragmentation, special inodes, allocated-block scrub, SCO ES51K extended names and bounded dirty-state allocator recovery, including documented R4 active-state encodings and refusal of bad-block-marked volumes. Tests cover twenty-nine format combinations, offset-aware writes and native timestamp updates. Clean-state free-list damage and incorrect positive inode reference counts can now be repaired where the independently validated ownership graph establishes the original allocation and reference counts. Repair interruption, duplicate-name rejection, and disconnected regular-file recovery are tested. Original V7 PDP zero-link reserved inode semantics and bidirectional image exchange against the original Unix code are qualified.

Original archived PDP System V and Xenix 1KiB media pass native read/write/remount tests. Pre-signature PDP System V preserves the native superblock device-information fields using explicitly selected Common V2 options for mutation. Single-map unlogged AFS/EAFS 1KiB LE allocation and writes are implemented. Other bitmap geometries retain unknown ranges and refuse writes; logged media refuse mutation. ISC long names, multi-map bitmap allocation, log replay, ambiguous structural repair, other original media profiles and physical BOOT remain unqualified. This is not a claim of full historical-family completion.

Development source implements recovery of disconnected acyclic directory subtrees and independently provable parent references. New corruption fixtures require exact-revision CI qualification; ambiguous cycles and multiple parents remain refused.

Development selector 20 / probe 17 adds the distinct Tandy 68000 Xenix 3.x 512-byte big-endian layout, including its 50-entry allocator and clean-state byte. Native CI and independently archived Tandy media qualification are distinct requirements.

Development selectors 21/22 add explicitly selected early Altos/TRS-Xenix V7-derived layouts. They preserve the native clean-state byte and use the shared engine. Original media qualification remains outstanding.

ES51K development formatting supports six block-size/endian combinations (18, 23–27), with long-name mutation fixtures covering both host sector sizes. Bitmap allocation remains distinct.

Native single-map unlogged AFS/EAFS 1KiB LE allocation, formatting, mutation and repair are implemented in development source (selectors 28/29). Pinned independently produced SCO media verifies the bitmap coordinate interpretation. Original logged volumes remain read-only, and multi-map geometry/log replay remain outstanding; Native tests and original-media allocation/namespace checks passed at 3ae3dcf.

Single-list multi-map bitmap reading, formatting, mutation and repair implemented with strict ownership validation and structural corruption fixtures, using selectors 28/29. Original multi-map media qualification remains outstanding. Multi-list and logged layouts remain outside the writable profile.

Multi-list native allocation/formatting/repair implementation added for the bounded pointer-array interpretation, with 24-bit geometry and constant-time reserved-map accounting. Original multi-list media qualification remains outstanding.

Documented SCO cluster sizes 1/2/4/8/16 supported on read and native formatting; locality-aware allocation implemented, with invalid option rejection before writes.

Classic SCO log protection and native UNIX backslash-name handling implemented. Original ISC installation and installed-disk evidence tools remain research-only; S5L and intent replay are not implemented.

## Version 1.0.0 — stable qualification scope

This version promotes the independent Common V2 provider within its documented supported profiles; it is not a claim of universal historical-format support. Version 0.5.0 remains available as a rollback reference.

Operation-local inode and directory block cursors, geometry-sized staged changes, and preservation of unchanged free stacks or bitmaps. Explicit recovery always reconstructs the allocator. Full pre- and post-mutation ownership and namespace checks remain mandatory.

Directory lookup host reads: 44 -> 3. Existing-file overwrite: 434 -> 30 host reads; 6 -> 4 host writes. These are identical-fixture measurements rather than physical storage or universal performance guarantees. Earlier qualification [run 46254231587](https://github.com/Infiltrator-Projects/Filesystem-SysV/actions/runs/46254231587) established 200,000 seeded model operations, eight independent concurrently mounted volumes (16,000 operations), 512- and 4096-byte host sectors and independent native-media exchange. The final branch and merged revision must independently pass all executable release gates.

The superseded monolithic provider harness is removed. The fresh qualify_sysv.c model, independent byte-authored firmware fixture, recovery and relocation checks are the primary qualification; original V7, archived historical disks and SCO bitmap structural oracles remain separate specialized gates.

29 native format selectors, R2/R4, V7, Coherent, Xenix, ES51K, and the supported unlogged AFS/EAFS bitmap profiles. Logged-volume mutation, ISC S5L long names, additional unqualified historical variants, physical UEFI execution and ambiguous damage repair are not included in the stable scope. Original multi-list bitmap compatibility is not independently established.

The published assets must be the generic amd64 DEB and native source-first RUN only, generated by the exact-revision release workflow. No kernel VFS/FUSE or external formatters participate in production operations.

Post-1.0.0: native replacement rename implemented across the shared namespace engine, with all 29 selectors exercised by the new qualification fixture. ISC S5L and SCO logged mutation remain outside the implemented scope.

## Post-1.0.0 native ISC S5L implementation

Main adds selectors 30, 31 and 32 for little-endian S5L 512-, 1024- and 2048-byte blocks, respectively, with probe ID 20 and the original superblock block types 0x10, 0x20 and 0x30. The original Interactive UNIX 4.1.1 s5dir.h and recovered s5l_direnter, s5l_lookup and s5l_dirrewrite routines establish 16-byte records, fourteen name bytes per record, continuation inode 0xfffe, and the actual inode in the last record. Short names use ordinary records. Names through 512 bytes are supported; SCO's 0xffff marker and 255-byte limit remain separate. The shared native mutation engine covers creation, replacement rename, hardlinks, removal and recovery; the freestanding reader shares the same decoder. The 1KiB driver is the original implementation evidence; the other two block sizes follow the original header declarations and the existing R4 geometry engine. Original-media exchange and ISC-specific dumped-bitmap recovery are not yet established. SCO logged-volume replay remains unimplemented. No proprietary driver code or external utility is linked or executed by the production provider. Exact revision CI, not the immutable 1.0.0 release, qualifies this development change.
