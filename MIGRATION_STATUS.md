# SysV Common V2 migration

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
