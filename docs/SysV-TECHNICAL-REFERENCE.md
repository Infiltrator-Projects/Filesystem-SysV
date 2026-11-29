# System V R4: technical reference

> **Current repository boundary — System V Release 4 (S5).** This repository retains the pre-separation combined engine pending extraction. Its intended scope is R4 and the assigned SCO/ISC native variants (including AFS/EAFS and long-name extensions); their existing implementation limits remain applicable. R2, pre-signature PDP-11 System V, UNIX V7, COHERENT, XENIX System V, Tandy 68000 XENIX and V7-derived XENIX now have separate repository targets. Block size and byte order remain native modes. Neither the old combined release nor its completion record establishes completion of the separated R4 provider. Its existing `sysv` identity, `SYSV.so` and installation references are historical/current combined-build names pending code and package migration; no renamed binary or new release is claimed.

## Historical family and variant boundaries

The System V filesystem descends from early Unix inode-based file storage. The related Xenix, System V Release 2, System V Release 4, Coherent and Seventh Edition layouts share important ideas but differ in superblock placement, field alignment, byte order and allocator details. Treat each as a specific profile, not a single interchangeable encoding. Root inode is 2 and inode 1 is traditionally associated with bad blocks. Inode zero means no object. Filesystem zones are allocation units and must be distinguished from host sectors and device I/O buffers.

## Volume identification and placement

The typical layout is a reserved boot region, superblock, contiguous inode table and data area. Xenix commonly places its 1024-byte superblock at volume byte 1024, while System V and Coherent commonly place the 512-byte superblock at byte 512. Some System V Release 2 images reserve a whole leading track; zone addresses then need the corresponding profile-specific offset. System V supports profiles with 512, 1024 and 2048-byte zones. Coherent normally uses 512. Never identify a variant solely by a guessed block size; confirm superblock structure, root inode and plausible filesystem bounds.

## Byte order and profile selection

System V and Xenix on-disk numeric encoding depends on their platform lineage; the commonly encountered x86 profile is little-endian. Coherent uses little-endian 16-bit words but a 32-bit PDP-style ordering: the higher 16-bit word precedes the lower 16-bit word. Packed 24-bit inode zone addresses require separate decoding rules and must not be read as host integers. Coherent lacks a reliable magic constant; use cross-validated geometry, expected field layout and root directory evidence. Reject ambiguous profiles for writes. V7 also needs independent identification and does not become System V merely because its inode record looks similar.

The imported sysv.h defines Xenix, SysV4, SysV2 and Coherent as separate host interpretations. SYSV_MAGIC_BASE-derived VFS identifiers are not on-media signatures; use the variant detection and byte-order evidence in super.c. Unambiguous profile admission is mandatory before writes.

## System V Release 4 superblock

Relative offsets in the four-byte-aligned 512-byte layout: first data zone at 0 (16 bits), total zones at 4, free-stack count at 8 (16 bits), fifty 32-bit free-zone entries beginning at 12. Free-inode cache count at 212, one hundred 16-bit inode entries from 216, state bytes from 416, update time at 420, device information from 424, free-zone total at 432, free-inode total at 436, volume and pack names at 440 and 446. State at 500, magic at 504, zone-size type at 508. The clean-state relation uses 0x7C269D38 minus the update time. Apply the relation only to the verified Release 4 profile.

## Release 2, Xenix and Coherent differences

Release 2 uses two-byte alignment: first data zone at 0, total zones at 2, free-zone count at 6, fifty free-zone entries from 8, inode cache count at 208, cache at 210, status bytes from 410 and update time at 414. Free totals at 426/430; volume and pack names at 432/438; state, magic and type occupy the same final offsets 500/504/508. Its documented clean state is 0xCB096F43. Xenix uses a 100-entry free stack and 100-inode cache within a larger superblock; the clean byte is 0x46. Coherent uses 64 free-stack entries and 100 inode-cache entries plus interleave parameters. Do not apply Release 4 offsets to these layouts.

## Inode table and record inventory

The inode table is addressed according to the selected profile's inode-table start. Each 64-byte inode contains 16-bit mode at 0, links at 2, UID at 4, GID at 6, 32-bit file length at 8, thirteen three-byte zone addresses at 12 through 50, generation byte at 51, and 32-bit access, modification and inode-change timestamps at 52, 56 and 60. To locate inode n, add 64 times (n-1) to the table's starting byte. Validate against the first data zone and maximum available inode slots. Device-special inodes can interpret the mapping field differently from ordinary files. A nonzero link count alone does not validate a mode or data mapping.

## Direct and indirect block mapping

There are ten direct addresses followed by single, double and triple indirect roots. Indirect blocks store 32-bit entries, so a 1024-byte zone contains 256 pointers. Logical zones 0 through 9 are direct, 10 through 265 are singly indirect, 266 through 65801 are doubly indirect, and the following range is triply indirect. For a doubly indirect logical zone 500, subtract 266 to obtain 234; select entry 0 in the outer block and entry 234 in the inner block. Convert the final physical zone to bytes using the selected profile. Treat zero addresses as absent mappings where the format permits holes; bound traversal against file length, address width and volume geometry.

## Directories and link semantics

The ordinary directory record is 16 bytes: a 16-bit inode number followed by fourteen filename bytes, with shorter names padded by zeros. Do not require a terminator when a full-width name uses all fourteen bytes. Unused slots carry inode zero. Traverse directory data through the same mapping machinery as other files, enforcing record alignment and inode bounds. Dot and dot-dot establish local and parent references. Hard links share inode identity; removing a directory name decrements its link count and reclaims storage only after the final valid reference and any host open-handle semantics are resolved. Historical symbolic-link conventions vary by profile.

## Free-zone stack algorithm

The superblock contains a cache of free-zone addresses. This is not a bitmap and not a linked list with a pointer in every free zone. When allocation pops the last address in a chunk, that zone carries the next chunk of free addresses. Decode its count and entries according to the selected layout, load the next cache, then allocate the popped zone. Freeing into a full cache writes the existing chunk into the newly freed zone and resets the cache to point to it. Some profiles use a zero sentinel; Coherent uses a zeroed terminating chunk. Validate every count and address, detect repeated zones and cycles, and update total counters without underflow. Free inodes are cached separately and replenished by scanning the inode table.

## Writes and crash consistency

The classic layouts do not provide a general metadata journal. Creating a file requires an allocated inode and directory slot; extension may allocate indirect metadata and payload zones. Never publish uninitialised pointer blocks or return a referenced zone to the free stack. Truncate must release indirect subtrees safely after removing references. Dirty/clean state and superblock update ordering differ among profiles. Preserve reserved and interleave metadata. A relocation changes the owning direct or indirect pointer after copying and verifying data; reinsert the old zone into the free-list structure only after publication is safe. Validate failure ordering and native repair compatibility before writes are allowed.

## Independent consistency checking

Reconstruct every live inode's zone ownership, including indirect nodes and metadata, and compare it with the complete free-stack traversal. Detect invalid addresses, duplicate claims, zones absent from both sets, cycles in free chunks, inode-cache duplication and mismatched link counts. Distinguish bad-block reservations from leaks. Verify root and parent relationships and count all reachable inode references. Test each profile independently with zero-filled sparse data, full fourteen-byte names, direct-to-indirect boundaries, empty and full free stacks, mixed-endian fields and deliberately damaged superblocks. Do not repair ambiguities by assuming a different System V profile.

## Implementation and qualification boundary

The independent provider uses Common V2: https://github.com/Infiltrator-Projects/Libraries/blob/main/docs/FILESYSTEM_COMMON_ABI_V2.md . Negotiate actual operation masks and media profiles. Distinguish unsupported, corrupt, I/O and stale-handle results. Require bounded host I/O, exclusive unmounted ownership and durable flush before mutation. Test Media and Defragmenter consume the same engine, not separate format parsers. Hosted and freestanding binaries, relocation, recovery, BOOT, kernel integration and packages require separate exact-source evidence. Current support belongs to the repository README and qualification records. The intended package paths are /System/Filesystems/ and /System/Resources/Documentation/; the reference is not an installation or release-status claim.

## Sources and qualification boundary

Independent technical documentation: https://docs.kernel.org/6.8/filesystems/sysv-fs.html . Field-layout and algorithm references: https://github.com/torvalds/linux/tree/v6.12/fs/sysv and include/linux/sysv_fs.h. Seek original Xenix, AT&T and Coherent formatter/checker media for fixture validation. The historic Linux implementation is a useful interoperability oracle but is not a complete specification of every Unix-derived variant. Test each admitted profile against independent images for variant identification (including ambiguous superblocks), address packing and indirect arithmetic, free-list chunk alignment and loops, and clean-state handling. Original implementation evidence does not establish a qualified provider.

Retained source: https://github.com/Infiltrator-Projects/Filesystems/blob/101026021d9088d80b7f0f472d9061f0e2c688a3/native/filesystems/sysv/linux/sysv.h (blob 0a48b2e7ed).

## Native repair and independent V7 exchange qualification

A clean-state marker does not prove allocator integrity. Under an exclusive writable mount, the provider may reconstruct allocation from the complete, independently verified inode ownership graph when a signed format has a corrupt free list. Explicit repair first durably publishes the dirty state, then writes reconstructed free-chain metadata and provable positive link counts, and publishes the clean state only after successful validation. Directory name uniqueness is checked using hashed lookup with exact name comparisons; ambiguous names, unreachable allocated inodes, cross-linked blocks and unprovable ownership are not silently discarded. An interrupted repair remains recoverable from the independent graph. The original V7 reserved bad-block inode may have zero links; this is not a free ordinary inode.

The CI V7 PDP oracle uses original Unix code adapted by retro-fuse at pinned revision fcbc8e99475c176643c891220aceb8d236690868. Each implementation formats an image and writes a file spanning direct and indirect blocks; the other implementation reads and modifies that image, and the original reader verifies the data. This independent test is not a production dependency. It qualifies V7 PDP, not the other historical formats by inference.

## Archived media and disconnected-file recovery

A disconnected positive-link regular inode with independently established unique block ownership can be reattached under lost+found (or the root if absent). The generated name is deterministic and collision-checked. Original file contents are preserved; original names cannot be inferred. Disconnected directory graphs, cross-linked allocation and ambiguous names are refused.

The archived PDP System V root image has the 512-byte pre-signature superblock with device information at byte 418, free totals at 426 and 430 and volume label at 432. V7 puts its free totals and label at different offsets; a valid inode tree alone does not establish which tail applies. Explicit Common V2 options `sysv` / `pdp-s5-stateless` select the historical System V tail for writes. Read-only identification uses corroborating allocator evidence. The archived Xenix floppy demonstrates the 1024-byte superblock at byte 1024 and the original clean byte 0x46. Disposable copies of both original images undergo native create/write/remount/read/remove and allocation verification in CI.

AFS/EAFS use the R4 inode layout with the bitmap marker 0xffff and, for EAFS, extended directory slots. Native reads verify file ownership, but the proprietary bitmap is not decoded. The provider never marks unknown blocks free and refuses writable mounts, repair and relocation for these profiles.

## Version 1.0.0 — stable qualification scope

This version promotes the independent Common V2 provider within its documented supported profiles; it is not a claim of universal historical-format support. Version 0.5.0 remains available as a rollback reference.

Operation-local inode and directory block cursors, geometry-sized staged changes, and preservation of unchanged free stacks or bitmaps. Explicit recovery always reconstructs the allocator. Full pre- and post-mutation ownership and namespace checks remain mandatory.

Directory lookup host reads: 44 -> 3. Existing-file overwrite: 434 -> 30 host reads; 6 -> 4 host writes. These are identical-fixture measurements rather than physical storage or universal performance guarantees. Earlier qualification [run 46254231587](https://github.com/Infiltrator-Projects/Filesystem-SysV/actions/runs/46254231587) established 200,000 seeded model operations, eight independent concurrently mounted volumes (16,000 operations), 512- and 4096-byte host sectors and independent native-media exchange. The final branch and merged revision must independently pass all executable release gates.

The superseded monolithic provider harness is removed. The fresh qualify_sysv.c model, independent byte-authored firmware fixture, recovery and relocation checks are the primary qualification; original V7, archived historical disks and SCO bitmap structural oracles remain separate specialized gates.

29 native format selectors, R2/R4, V7, Coherent, Xenix, ES51K, and the supported unlogged AFS/EAFS bitmap profiles. Logged-volume mutation, ISC S5L long names, additional unqualified historical variants, physical UEFI execution and ambiguous damage repair are not included in the stable scope. Original multi-list bitmap compatibility is not independently established.

The published assets must be the generic amd64 DEB and native source-first RUN only, generated by the exact-revision release workflow. No kernel VFS/FUSE or external formatters participate in production operations.

## Post-1.0.0 native ISC S5L implementation

Main adds selectors 30, 31 and 32 for little-endian S5L 512-, 1024- and 2048-byte blocks, respectively, with probe ID 20 and the original superblock block types 0x10, 0x20 and 0x30. The original Interactive UNIX 4.1.1 s5dir.h and recovered s5l_direnter, s5l_lookup and s5l_dirrewrite routines establish 16-byte records, fourteen name bytes per record, continuation inode 0xfffe, and the actual inode in the last record. Short names use ordinary records. Names through 512 bytes are supported; SCO's 0xffff marker and 255-byte limit remain separate. The shared native mutation engine covers creation, replacement rename, hardlinks, removal and recovery; the freestanding reader shares the same decoder. The 1KiB driver is the original implementation evidence; the other two block sizes follow the original header declarations and the existing R4 geometry engine. Original-media exchange and ISC-specific dumped-bitmap recovery are not yet established. SCO logged-volume replay remains unimplemented. No proprietary driver code or external utility is linked or executed by the production provider. Exact revision CI, not the immutable 1.0.0 release, qualifies this development change.
