# SysV Common V2 migration

Implemented System V R2/R4 with both byte orders and all three block sizes, native V7 LE/PDP, Coherent PDP, 1KiB Xenix LE/BE, recognized System V track prefixes, native namespace/data/metadata mutation, link operations, sparse indirect allocation and truncation, labels, allocation ownership/namespace validation, dense-file defragmentation and bounded dirty-state allocator recovery. Tests cover seventeen format combinations, offset-aware writes and native timestamp updates.

Not a full-format completion claim: independent vintage-media qualification, SCO EAFS and ISC long names, other Xenix layouts, sparse extent mapping/relocation, ambiguous structural repair and physical BOOT qualification remain outstanding.
