# SysV Common V2 migration

Implemented System V R2/R4 with both byte orders and all three block sizes, native V7 LE/PDP, Coherent PDP, 1KiB Xenix LE/BE, recognized System V track prefixes, native namespace/data/metadata mutation, link operations, sparse indirect allocation and truncation, labels, allocation ownership/namespace validation, sparse-aware file and whole-volume defragmentation, special inodes, allocated-block scrub, SCO ES51K extended names and bounded dirty-state allocator recovery, including documented R4 active-state encodings and refusal of bad-block-marked volumes. Tests cover eighteen format combinations, offset-aware writes and native timestamp updates.

Not a full-format completion claim: independent vintage-media qualification, SCO AFS/EAFS bitmap allocation and ISC long names, other Xenix layouts, ambiguous structural repair and physical BOOT qualification remain outstanding.
