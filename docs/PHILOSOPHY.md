# Engineering Philosophy

> **Current repository boundary — System V Release 4 (S5).** This repository retains the pre-separation combined engine pending extraction. Its intended scope is R4 and the assigned SCO/ISC native variants (including AFS/EAFS and long-name extensions); their existing implementation limits remain applicable. R2, pre-signature PDP-11 System V, UNIX V7, COHERENT, XENIX System V, Tandy 68000 XENIX and V7-derived XENIX now have separate repository targets. Block size and byte order remain native modes. Neither the old combined release nor its completion record establishes completion of the separated R4 provider. Its existing `sysv` identity, `SYSV.so` and installation references are historical/current combined-build names pending code and package migration; no renamed binary or new release is claimed.

Filesystem-SysV-R4 adopts the [Infiltrator Engineering Philosophy](https://github.com/Infiltrator-Projects/Libraries/blob/main/docs/PHILOSOPHY.md). Engineering excellence, reliability, disciplined simplicity and postgraduate-level reasoning govern source and documentation.

## Ownership and ABI

One assigned format family, one native C/C++ engine, one distributable Common V2 shared object; the existing combined build must be separated before this contract is satisfied. Common owns the [V2 ABI](https://github.com/Infiltrator-Projects/Libraries/blob/main/docs/FILESYSTEM_COMMON_ABI_V2.md). BOOT, Kernel, Files, Disks, Setup, Test Media and Defragmenter consume it; no legacy ABI, FUSE, duplicate parser or separate format driver. Hosted and freestanding profiles require independent validation.

## Integrity and failure

Validate geometry, features, metadata, arithmetic and bounds. Specify locking, transaction ordering, durability and recovery. Unsupported operations fail closed without media mutation. Preserve inherited source and attribution.

## Evidence and craftsmanship

Use independent media, malformed fixtures, fault injection and packaged-binary tests. Compilation and ABI recognition do not prove integrity or bootability. Single main branch; generic amd64 .deb, source-downloading CPU-native .run and GitHub-generated source ZIP only. No Python in new implementation or installer. Maintain concise Markdown and an accurate illustrated PDF manual as capabilities are qualified.
