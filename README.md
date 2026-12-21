# BYTE Engineering — Unified Single-File `.sh` Suite v1.1 (AB v3.14 + CODM Auto-Update v1.1 / Stage 2.14)

Hardened, optimized, **strict All-OFF on boot** unified suite packed by GitHub Actions into ONE self-extracting `byte_suite.sh`.

## What's Upgraded in v1.1

- **`client/codm_auto_update.cpp` v1.1 (100% Read-Only, All 6 Audit Bugs Fixed):**
  - Page-by-page (4 KiB) batched `.data/.bss` scan (`128` pages/ioctl) so unmapped/zero pages never abort neighboring pages.
  - Read-only `ReadTextPatch()` GUP fault-in fallback for cold `.text` ARM64 instruction decoding (`set_AimRotation`, `GetAssitAimSpeed`, `get_IsFiring`, skill getters).
  - ELF64-verified `libunity.so` executable cluster anchoring + guard-gap-safe `[anon:.bss]` capture.
  - Negative caching for non-class heap pointers, bulk `FieldInfo[]` reads, batched `MethodInfo` + string reads, independent `LocalCtrl` `static_fields` calibration (`+0x0..+0x38`), and deduplicated `0x080..0x200` `MainCamera` VP matrix scan.
  - Core-verification guard (`CoreVerified=1/0`) so running from Lobby never overwrites a working `/data/local/tmp/codm_offsets.ini`.
- **`overlay/ab_overlay.cpp` v3.14 (Strict All-OFF Boot + Hot-Reload INI):**
  - Every ESP, Loot, Radar, and Stretch toggle starts **OFF** on boot, activating True Zero-Background Idle (`0` ioctls, `0` `/proc` scans) until you enable what you want.
  - Added live **Reload `ab_offsets.ini`** button in Settings + bumped config version (`135`).
- **`tools/patch_byte_overlay_stage214.py` v1.1:**
  - Auto-patches your `overlay/byte_overlay.cpp` (when present in `overlay/`) with runtime `codm_offsets.ini`, live reload button, multi-region PID detect, and strict All-OFF boot defaults.
- **`tools/pack_single_sh.sh` v1.1:**
  - Interactive menu (never auto-launches without choice), backs up existing `.ini` to `.bak`, refuses blind lobby overwrites, and wipes staging temp dirs after RAM load.

## Quick Run

```bash
sh /sdcard/Download/byte_suite.sh
```

**BYTE Engineering**
