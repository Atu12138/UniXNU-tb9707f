# Clean-Machine Bootstrap Guide (TB-9707F / iPadOS 17.7.11 21H461)

Because `native-owner-*-candidate.macho` files contain prelinked Apple IPSW kernelcache code, they are never committed to GitHub. A fresh build host can bootstrap every intermediate artifact locally from its own `iPad_Pro_HFR_17.7.11_21H461_Restore.ipsw` in four steps, without needing QEMU.

## Prerequisites
- `UniXNU` and `UniXNU-tb9707f` checked out side-by-side.
- `Adreno650` open-source kernel driver cloned from `https://github.com/FFT-infra/Adreno650.git` (`d9113c6`) and exported via `ADRENO650_DRIVER=/path/to/Adreno650`.
- Darwin 23 (`iPadOS 17.7.11`) compatibility: `patches/xnu/zzyn-tb9707f-darwin23-compat.patch` provides the `VNODE_LOOKUP_NOFOLLOW_ANY` fallback for newer upstream `AppleKeyStoreState`, and `package/BootProgress.c` provides a weak fallback for `sheng_sched_has_active_gpu_render()` so static linking succeeds against newer upstream `ArmCpu`.

## Step 0: Stage-0 Minimal Bring-Up Kernel (Produces Initial `kernel.macho`)
To break the chicken-and-egg dependency where `ShengHidInput`, `build-gop-legacy-display.py`, and `build-virtio-mmio-bindings.py` require a reference prelink candidate:

1. Build `libBootProgress.a` first (`python3 scripts/build-boot-progress.py` inside the assembled tree), or temporarily comment out `"build-virtio-mmio-bindings.py ..."`, `"component:ShengHidInput"`, `"build-adreno650.py"`, and `"build-gop-legacy-display.py"` in `board.toml` `[kernel] scripts` while keeping `"build-boot-progress.py"`.
2. Configure with the Stage-0 bring-up config and run the initial kernel prelink:
   ```bash
   python3 ./unixnu defconfig -D /path/to/UniXNU-tb9707f tb9707f_bringup_defconfig
   python3 ./unixnu build kernel -D /path/to/UniXNU-tb9707f
   ```
   This produces `out/tb9707f/ipados-17.7.11-21H461/tb9707f/kernel/kernel.{macho,json}` containing the unmodified original 21H461 kexts.

## Step 1: Generate Storage Candidate & `gdb-stop.json` (No QEMU Needed)
This repository already ships `scripts/build-storage-candidate.py` and `scripts/write-live-snapshot.py` so you do **not** need `qemu-system-aarch64` or `gdb-stop.py`:

```bash
TREE="out/tb9707f/ipados-17.7.11-21H461/tb9707f/tree"
KERN="$PWD/out/tb9707f/ipados-17.7.11-21H461/tb9707f/kernel"

# 1a. Produce build/xnu-prelink/native-apfs-load-positive.{macho,json}
(cd "$TREE" && python3 scripts/build-storage-candidate.py "$KERN")

# 1b. Produce build/darwinboot-storage-native-metadata/gdb-stop.json from TB-9707F observed values
(cd "$TREE" && python3 scripts/write-live-snapshot.py \
  --meta 0xfffffff006add1d0 --svc 0xfffffff0093ad558 --link 0xfffffff0093ad558 \
  --blksz 0x90 --svcsz 0x88 \
  --tcr 0x580803510 --sctlr 0x30d0198d --ttbr0 0x48000000 --ttbr1 0x48001000)

# 1c. Run the storage ABI audit -> build/storage-abi/interface-audit.json
(cd "$TREE" && python3 scripts/audit-storage-interface.py)
```
(Reference pure-ABI outputs from TB-9707F are also provided under `docs/abi/interface-audit.json` and `docs/abi/mobile-graphics-legacy-abi.json` for cross-checking.)

## Step 2: Symlink Display & HID Candidates and Run Display ABI Audit
Both `build-gop-legacy-display.py` and `build-sheng-hid-input.py` accept any locally prelinked 21H461 candidate whose unmodified original kext hash matches (`plan['original_executable_sha256']['com.apple.iokit.IOHIDFamily'] == HID_TEXT_SHA`):

```bash
mkdir -p "$TREE/build/xnu-prelink"
ln -sf "$KERN/kernel.macho" "$TREE/build/xnu-prelink/native-owner-mobile-graphics-candidate.macho"
ln -sf "$KERN/kernel.json"  "$TREE/build/xnu-prelink/native-owner-mobile-graphics-candidate.json"
ln -sf "$KERN/kernel.macho" "$TREE/build/xnu-prelink/native-owner-ufs-cpu-desktop-v9-hid-init-candidate.macho"
ln -sf "$KERN/kernel.json"  "$TREE/build/xnu-prelink/native-owner-ufs-cpu-desktop-v9-hid-init-candidate.json"

(cd "$TREE" && python3 scripts/audit-mobile-graphics-legacy.py)
```

## Step 3: Full Build with `tb9707f_defconfig`
Restore `board.toml` `[kernel] scripts`, switch back to the full configuration, and run the complete build:
```bash
python3 ./unixnu defconfig -D /path/to/UniXNU-tb9707f tb9707f_defconfig
ADRENO650_DRIVER=/path/to/Adreno650 python3 ./unixnu build kernel -D /path/to/UniXNU-tb9707f
```
