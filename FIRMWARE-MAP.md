# Firmware tree map — read this before citing ANY extracted binary

There are **two different Sony firmware trees** in this project for
two different camera platforms. Mixing them up caused real analysis
errors (see `experiments/divergent/DIVERGENT-IDEAS-2026-12-16.md`
provenance correction). Rules first, details below.

> `experiments/` paths cited here are maintainer research notes kept on the
> Gitea-only branch `private/research`; they are not in public clones.

## Rules

1. **A7R3 = ARM32 tree only.** If a file is ELF64/AArch64 or its
   vermagic is `4.9.337-scel`, it is **not** A7R3. Stop and re-source.
2. Always check `Class`/`Machine` (llvm-readelf -h) and vermagic
   (readelf -p .modinfo) before using offsets/symbols for A7R3 work.
3. Ground truth for A7R3 binaries = files **pulled live from the
   camera** (service-shell verified reads, e.g.
   `experiments/phase1b_sicd_bench/libInfraMediaCommon.so` — kept
   local only, not committed — SHA256 `0e387781…`, identical to the
   hud tree copy).
4. Sibling-platform (A64) findings may be used for *architecture*
   understanding only. Offsets, struct layouts, and symbol addresses
   must be re-verified in the A7R3 ARM32 binaries before any patching.

## Tree 1 — A7R3 (ILCE-7RM3) ★ canonical for this project

- Path: `<A7R3 hud extraction>/` (local only; the `lib` folder is what `.env.local` `A7R3_FW_LIB_DIR` points at)
- Platform: ARM32 (Thumb-2), Linux **3.0.27_nl-rt106+** SMP PREEMPT,
  GCC 4.5.1 Sony CE 2019 (vmlinux banner)
- Contents: `files/usr/lib` (ARM32 libs: libObj.so 19.5 MB, libmpr.so,
  viewUnified*.so, libInfraFsys.so, …), `files/usr/bin` (sen.elf,
  bootin.elf, …), `files/usr/kmod` (ARM32 .ko, e.g. mmc_drv.ko
  224,592 B), `fat_files/partition_3/` (av-cam.bin — see the av-cam caveat below), `fat_files/partition_2/`
  (/setting contents: Backup.bin, DmmConfig.bin, psd.bin, facerec*).
- **av-cam caveat (corrected 2026-12-16):** A7R3's RTOS image is the
  **18.2 MB** `partition_3/av-cam.bin` in this tree (build path
  `171H/171H.DSLR.…diadem.set`, ORIL v4 ARM32, same partition as
  A7R3's ARM32 vmlinux+initrd). The 12.7 MB AArch64 av-cam in
  `固件\extracted\partitions\nflasha3\` belongs to Tree 2's platform
  (191H build path) — div_A initially attributed it backwards;
  its MLUT/QT600M/XAVC-480 findings are **not** A7R3 capabilities.
  A7R3-relevant av-cam assets are in the 18 MB image (e.g.
  SystemCmd ×171, ZpdFittingTbl, GOLFSHOT/SAN strings — model
  gating within 171H family still to be confirmed).
- Evidence of identity: live-pulled `libInfraMediaCommon.so` hashes
  identical to this tree's copy; live kernel vermagic
  `3.0.27_nl-rt106+` (custom .ko loads successfully).

## Tree 2 — A7M4 v6.02 (AArch64) ✗ NOT A7R3

- Path: `<qemu workspace>/固件/extracted/` (local only)
  (`partitions/nflasha15/` = A64 rootfs, `firmware_tar/` = raw package)
- Platform: AArch64, Linux **4.9.337-scel**, Sony CE GCC 6.4.0
- Identity evidence: `extracted/metadata.json` =
  `{cipher: CXD90057_k8, model: 0x1030081, version: 6.02}` +
  `firmware_size 753267200` matching `固件\a7m4 6.02\BODYDATA.DAT`
  (757,480,856 B) next door — i.e. this tree is the unpacked form
  of that A7M4 v6.02 package.
- Contents include things A7R3 does not have: `appFw.so` (98 MB),
  `libInfraSKD.so`/`libInfraCryptCore.so` (Wibu CodeMeter),
  CCPF/KVS WebRTC cloud stack, A64 `libObj.so` (2.88 MB),
  A64 `.ko` set (mmc_drv.ko 464,736 B, usbg_*.ko, nvme-core, …).
- Per-model siblings in the same folder (raw .DAT packages, some
  with their own extracted subtrees — also **not** A7R3):
  `a7m4 1.05/`, `a7r4 1.1/`, `a7r4 1.20/`, `zv1m2 2.01/`.

## Which reports used which tree

| Report | Tree | Valid for A7R3? |
|---|---|---|
| Scheme B M0 (subA–subF, phase1b_sicd_bench) | live-pulled ARM32 + hud | ✅ (offsets re-verified live) |
| Phase 1B bench, DMM survey, UHS-II live reads | live camera | ✅ |
| div_A av-cam | both (flagged in report) | ⚠️ use the 18.2 MB `partition_3/av-cam.bin` (Tree 1) only; the 12.7 MB `nflasha3` image is Tree 2 |
| div_AB appFw, div_AC SKD/CCPF/KVS | **Tree 2 (A7M4)** | ❌ sibling reference only |
| div_R kmod catalog (121 A64 .ko) | **Tree 2** | ❌ redo from hud `files/usr/kmod` for A7R3 |
| div_Y mystery kmods | **Tree 2** | ❌ same |
| div_E USB (kernel parts) | Tree 2 .ko + ARM libs | ⚠️ userspace parts ✅, kernel offsets ❌ |
| div_H DMM (dmm.ko part) | Tree 2 .ko; DmmConfig from Tree 1 | ⚠️ catalog ✅, internals reference only |
| All other div_* (C,D,F,G,I,J,K,L,M,N,O,P,Q,S,T,U,V,W,X,Z,AA) | Tree 1 (hud ARM32) | ✅ (G cross-checked IDs in both) |

## Quick self-check before citing any binary

```
llvm-readelf -h <file> | grep -E "Class|Machine"   # want ELF32 + ARM for A7R3
llvm-readelf -p .modinfo <file.ko> | grep vermagic # want 3.0.27_nl-rt106+
```
