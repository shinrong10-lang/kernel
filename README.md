# BYTE Engineering — Unified Single-File `.sh` Suite v1.2 (Complete AB v3.14 + CODM Stage 3.0 + Auto-Updaters)

Everything is now **100% bundled** inside one repo and compiled by GitHub Actions into **ONE self-extracting `byte_suite.sh`** (`byte_suite_single_sh-v1_2`) — including BOTH overlays (`libab_overlay.so` + `libbyte_overlay.so`), BOTH auto-updaters (`ab_auto_update` v1.8 + `codm_auto_update` v1.7), `byte_overlay.dex`, `byte_skills.ini`, and `byte_mem.ko` (`hide_module=1`, `silent_log=1`).

## Key Fixes in v1.2

- **Bundled `overlay/byte_overlay.cpp` (Stage 3.0) + `overlay/byte_skills.ini`:** Option `[3]` in `byte_suite.sh` now works out of the box with zero external files needed. Pure-external 100% read-only CODM overlay with Strict All-OFF boot (True Zero-Background Idle), StudioUI (Light Glass + 7 Dark Glass themes), 0ms live VP projection, 3D Skeleton, HP/Name/Distance/BR Skill ESP, 2D Circular Mini-Radar, and live **Reload Offsets + Skills INI** button.
- **`client/codm_auto_update.cpp` v1.7:** Adds read-only `process_vm_readv()` fallback inside `ReadPagedBytes()` so cold/zram-swapped TiMi arena pages (`StoryGame`, `MatchGame`, `PlayerPawn`, `Pawn`, `PVEACSPawn`, `PlayerInfo`, `AttackableInfo`) fault in cleanly even when an older `byte_mem.ko` (`Driver HasTextPatch=0`) is still loaded in RAM.

## Run on Phone

```sh
sh /sdcard/Download/byte_suite.sh
```

**BYTE Engineering**
