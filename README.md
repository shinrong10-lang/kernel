# BYTE GKI 6.1 Kernel Mod Starter (`android14-6.1` — v3.2 Hardened)

Built for **Redmi Turbo 3 (`peridot`)** — `6.1.138-android14-11-g0c3d559bcd85-ab14529422` (`CONFIG_CFI_CLANG=y`, `CONFIG_MODVERSIONS=y`).

## What's New in v3.2
- **Fixed Clang 17 / NDK r30 build errors:** Uses `module_param_named(dev_name, byte_dev_name, ...)` to avoid `<linux/device.h>` `dev_name()` collision, and wires `kBaseGameAllPawns` as a live probe fallback so `-Werror -Wunused-const-variable` passes cleanly.
- **Safe page pinning:** `get_page_unless_zero()` + `put_page()` in both R/W and pointer-chain walks (prevents MGLRU reclaim races).
- **ARM64 TBI untagging:** Automatically strips Android Scudo/MTE top-byte pointer tags (`0xb4...`) while rejecting kernel TTBR1 addresses.
- **Pointer-chain ioctls:** `BYTE_IOC_CHAIN_READ` + `BYTE_IOC_BATCH_CHAIN_READ` (up to 8 hops in one syscall, with strict 8-byte alignment & overflow guards).
- **Runtime stealth controls:** Custom device node name (`insmod byte_mem.ko dev_name=diag_ipc0`), plus optional `silent_log=1` and `hide_module=1` GitHub Actions flags.

## Quick Start (Zero PC Required — GitHub Actions)
1. Upload all files from this ZIP into your GitHub repository (replacing old files and keeping `.github/workflows/build.yml`).
2. Open **Actions** → **Build BYTE GKI 6.1 Kernel Mod (v3)** → **Run workflow** (leave `hide_module=0` and `silent_log=0` for testing).
3. Download both artifacts: `byte_mem.ko` and `byte_client`.

## Safe Temp-Root Testing on Redmi Turbo 3 (RAM-Only)
Never flash `boot.img` / `init_boot.img` and never put untested `.ko` modules into boot scripts:

```bash
su
cp /sdcard/Download/byte_mem.ko /data/local/tmp/
cp /sdcard/Download/byte_client /data/local/tmp/
chmod 755 /data/local/tmp/byte_client

# 1. Load into RAM & run self-test + live CODM probe (run in training room / match)
insmod /data/local/tmp/byte_mem.ko
/data/local/tmp/byte_client com.garena.game.codm libunity.so --probe
rmmod byte_mem

# 2. Optional custom device node test
insmod /data/local/tmp/byte_mem.ko dev_name=diag_ipc0
/data/local/tmp/byte_client com.garena.game.codm libunity.so --dev=/dev/diag_ipc0 --probe
rmmod byte_mem
```
