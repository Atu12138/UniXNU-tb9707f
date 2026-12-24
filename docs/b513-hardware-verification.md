# Lenovo Legion Y700 Gen 1 (TB-9707F) Hardware Verification (`b513`)

Verified on Lenovo Legion Y700 Gen 1 (`TB-9707F`, Qualcomm SM8250-AC / Snapdragon 870 / `kona`, 128 GiB UFS dual-boot `slot a` Android + `slot b` iPadOS 17.7.11 `21H461`).

## Verified Capabilities (`b500` – `b513`)

- **Boot & Dual-Boot Safety**: Boots iPadOS 17.7.11 (`21H461`) from `boot_b` with persistent 24 GiB Data carve-out at end of `userdata`, preserving Android on `slot a`.
- **CPU / SMP / Frequency / Thermal**: All 8 Kryo 585 cores online (`1804 / 2419 / 3187 MHz`) with active CPU frequency scaling (`cpufreq=3`) and thermal management (`pmgr=2`).
- **Display (120 Hz)**: 8.8" 2560×1600 Novatek NT36523 LCD via DPU scanout (`dpu-scanout=2`, `vsync=120`, `fb-bgra=1`), external backlight control (`BL700`), and physical power/volume buttons (`BTN700`).
- **GPU & Metal (Adreno 650 / Turnip + metal2vulkan)**:
  - Global sandbox GPU access (`NativeSandboxGrantProcess="*"`) for all system daemons, WebKit, `videocodecd`, widgets, and third-party apps.
  - Coalesced 1-wavefront (`8×8`) `uint4` shared-memory `32×32` landscape rotation compute kernel (`Y700Tiles341.h`): landscape 120 Hz frame rate improved from 37.7% to **84.0%** (`b507`).
  - Dynamic weak-owner source slot pool (`Y700SourceSlot`) eliminating Settings/modal flicker (`b500`).
  - Legacy MTLB v2.1/v2.2 (`MDSZ` + missing extended `ENDT` header) and legacy AIR bitcode (`METADATA_STRING_OLD`, `METADATA_OLD_NODE`, `METADATA_KIND`, implicit typed-pointer `GEP/LOAD/STORE/CALL`, and legacy `constexpr sampler` `inttoptr`) compatibility (`b511`–`b513`), verified with **Douyin (`Aweme`) smooth video playback**.
- **Touch & HID**: Novatek SPI touch (`touch=4`, `touch-hid=1`) with responsive multitouch and gesture navigation.
- **Wireless**: QCA6390 Wi-Fi (`ath11k`) internet connectivity verified (Safari, App Store, Douyin); QCA6390 Bluetooth (`bluetooth=1`, `bluetoothd` + `BlueTool` alive).
- **Audio**: Qualcomm ADSP + CS35L45 speaker audio (`ShengAudio.driver`) verified.
- **Battery & Power**: `BAT700` gauge reporting percentage, voltage, current, temperature, and charging state.
- **Diagnostics**: USB CDC-ACM control & serial telemetry channel (`qcom-usb-debug=1`, `qcom-usb-ctl=1`).

## Reference Build & Flash Commands

```sh
./unixnu build kernel payload -D ../UniXNU-tb9707f --uefi ../uefi-tb9707f --unique-chip-id 0x48413151
./unixnu bootimg -D ../UniXNU-tb9707f --uefi ../uefi-tb9707f --dtb ../uefi-tb9707f/Resources/DTBs/9707f.dtb
fastboot flash boot_b out/tb9707f/ipados-17.7.11-21H461/tb9707f/boot/boot.img
```
