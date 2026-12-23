# BYTE MLBB — Standalone External Kernel Launcher (Stage 1.1)

Dedicated **Mobile Legends: Bang Bang only** external kernel overlay + single-file launcher (`mlbb_helper.sh`).
Completely separate from your AB + CODM suite — zero Arena Breakout or CODM binaries/strings included.

- **Zero game hooks, zero MLBB memory writes** (reuses your existing deviceless kernel driver via `byte_mem::Client`)
- **45° Fountain-Basis Minimap Maphack** (works immediately using verified `BattleManager` / `ShowEntity` offsets)
- **External `/dev/uinput` Auto-Retribution** (draggable `RETRI` button ring + `Test Retri Tap Now` + Visual-Only `RETRI!` fallback)
- **Auto-Probed 3D World ESP** (`ShowBattleCamera` → native Unity `Camera` VP matrix)
- **Manual Seal** (`Seal Hook` button in Settings — no auto-seal)
- **Clean permissions** (`chmod 700` on `/data/local/tmp/.mlbb_rt` and `.so`, `chmod 600` on `.dex`)

## Directory Layout

```
byte_mlbb_only_v1_1/
├── .github/workflows/build_mlbb.yml   # GitHub Actions ARM64 build + packager
├── CMakeLists.txt                     # Android NDK build for libdc_mlbb.so
├── overlay/
│   ├── mlbb_offsets.hpp               # Verified MLBB 64-bit offsets (Stage 1.1)
│   └── mlbb_overlay.cpp               # MLBB external host module (7/7 JNI exports)
├── host/                              # Drop-in: DisplayCompositorHost.java (+ optional launch_args.txt)
├── third_party/imgui/                 # Drop-in: Dear ImGui + imgui_impl_opengl3
├── scripts/pack_mlbb_helper.sh        # Bundles .so + .dex -> single-file mlbb_helper.sh
└── tools/import_core_from_starter.sh  # Pulls ONLY shared core from your existing starter zip
```

## 1. Import Shared Core Files (Reuses Your Existing Deviceless Driver)

To talk to your already-installed deviceless kernel driver without guessing ioctls, import the 4 shared core pieces from your existing starter zip (e.g. `byte_gki61_kernel_starter_v5.8.zip`) — zero AB or CODM files are copied:

```bash
bash tools/import_core_from_starter.sh /path/to/byte_gki61_kernel_starter_v5.8.zip
```

That script imports:
- `overlay/byte_mem_client.hpp`
- `overlay/StudioFonts.h`
- `host/DisplayCompositorHost.java`
- `third_party/imgui/*` (`imgui_impl_opengl3.*` included)

It also prints any `app_process ... DisplayCompositorHost` launch lines found in your starter zip. If your `DisplayCompositorHost.main(String[] args)` expects different flags than `--lib __SO__ --dev __DEV__`, copy `host/launch_args.txt.example` to `host/launch_args.txt` and match those exact args before building.

## 2. Build via GitHub Actions

1. Create a **new** GitHub repo (e.g. `byte-mlbb-only`) and push this folder (after step 1).
2. Open **Actions → Build MLBB External Kernel Launcher → Run workflow**.
3. Download the `mlbb-external-launcher` artifact and grab `mlbb_helper.sh`.

## 3. Launch on Device

```sh
su -c "mkdir -p /data/local/tmp/.mlbb && chmod 700 /data/local/tmp/.mlbb"
# copy mlbb_helper.sh to /data/local/tmp/.mlbb/mlbb_helper.sh
su -c "chmod 700 /data/local/tmp/.mlbb/mlbb_helper.sh && sh /data/local/tmp/.mlbb/mlbb_helper.sh"
```

Shortcuts:
- `sh mlbb_helper.sh 1` → Launch MLBB overlay directly
- `sh mlbb_helper.sh 2` → View / delete `/data/local/tmp/.dc_m_diag.txt`
- `sh mlbb_helper.sh 3` → Stop overlay & wipe `/data/local/tmp/.mlbb_rt` + diag

*(Optional override if your Java host takes custom CLI args: `MLBB_HOST_ARGS="..." sh mlbb_helper.sh 1`)*

## 4. First-Run Practice Mode Checklist

1. Enter **MLBB Practice Mode** with **Retribution**.
2. Tap the floating pill → **Home** → verify `PID`, `BM: 0x...`, `Retri Dmg`, and `Uinput` status.
3. **Auto Retri** tab → enable **Drag Retri Crosshair** → drag the green ring onto your Retri button → disable drag → tap **Test Retri Tap Now**.
4. **Radar** tab → align the green frame over your minimap.
5. **Settings → Save Config**.
6. If 3D ESP shows `PROBING CAM` (or you want raw enemy skill/spell cooldown offsets next), tap **Settings → Dump Practice Diag**, then pull `/data/local/tmp/.dc_m_diag.txt`.

## Notes

- Compiled and verified locally against interface stubs (`g++ -std=c++17 -Wall -Wextra -Werror`).
- Full ARM64 NDK link runs in GitHub Actions once your real `byte_mem_client.hpp`, `StudioFonts.h`, `DisplayCompositorHost.java`, and `imgui/` are imported.
- Never run the AB/CODM overlay and MLBB overlay simultaneously — both bind `DisplayCompositorHost`.
