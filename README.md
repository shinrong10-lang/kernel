# BYTE Engineering — Arena Breakout Global (UE4) Pure-External Suite v3.13

Standalone, 100% read-only ARM64 GKI 6.1 kernel reader + frosted-glass external overlay for **Arena Breakout Global (`com.proximabeta.mf.uamo`)**.

## Repository Layout

- `driver/` & `include/` — GKI `android14-6.1` ARM64 read-only kernel module (`byte_mem.ko`) & UAPI header.
- `overlay/ab_overlay.cpp` (`v3.13`) — Frosted-glass split UI, big top-center Dynamic Island pill, Corner/Full/3D Box, 3D bone skeleton, `Root+0x320` live remote PMC tracking, zero-blink `RemotePlayerHoldCache`, `DecoyZone` suppression, real `ClientDummyInventoryMgr` ground loot, 2D draggable radar, Streamproof capture, and live raid debug dumper.
- `overlay/ab_offsets.hpp` — Default UE4 offset table (overridden automatically at runtime by `/data/local/tmp/ab_offsets.ini`).
- `overlay/ByteOverlayHost.java`, `overlay/StudioFonts.*`, `overlay/run_ab_overlay.sh` — `app_process64` SurfaceControl host, embedded font atlas, and launcher.
- `client/ab_auto_update.cpp` (`v1.8`) + `client/update_ab_offsets.sh` — On-device root auto-offset updater (generates `/data/local/tmp/ab_offsets.ini` and `ab_offsets.hpp`).
- `client/ab_sdk_dump.cpp` (`v1.4`) & `client/ab_probe.cpp` (`v1.1`) — Read-only UE4 reflection/skeleton dumper and memory probe.
- `.github/workflows/build.yml` — GitHub Actions CI building all 5 AB artifacts (`byte_mem_ko-android14-6.1-v3_3`, `ab_overlay-arm64-v3_13`, `ab_auto_update-arm64-v1_8`, `ab_sdk_dump-arm64-v1_4`, `ab_probe-arm64-v1_1`).

## Quick Deploy (Root `#` Shell, Alt Account)

```bash
pkill -f ByteOverlayHost 2>/dev/null || true

cp -f /sdcard/Download/libab_overlay.so /sdcard/Download/byte_overlay.dex /sdcard/Download/run_ab_overlay.sh /data/local/tmp/
chmod 755 /data/local/tmp/libab_overlay.so /data/local/tmp/run_ab_overlay.sh

# Optional: run once after a game patch to refresh /data/local/tmp/ab_offsets.ini
# cp -f /sdcard/Download/ab_auto_update /sdcard/Download/update_ab_offsets.sh /data/local/tmp/
# chmod 755 /data/local/tmp/ab_auto_update /data/local/tmp/update_ab_offsets.sh
# sh /data/local/tmp/update_ab_offsets.sh diag_ipc0

sh /data/local/tmp/run_ab_overlay.sh diag_ipc0
```

**BYTE Engineering — https://discord.gg/xbyte**
