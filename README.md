# UniXNU-tb9707f

Device repository for the **Lenovo Legion Y700 Gen 1 (`TB-9707F`)** tablet, Qualcomm
**SM8250-AC** (Snapdragon 870 / `kona`), targeting **iPadOS 17.7.11 (`21H461`)**.

| Repository | Contents |
| --- | --- |
| [UniXNU](https://github.com/UniXNU/UniXNU) | Build tools, component catalog, ARM64 and OS profiles |
| [UniXNU-sm8250-common](https://github.com/FFT-infra/UniXNU-sm8250-common) | Shared SM8250 resources: DTSI, config fragment, XNU patches, A650 GMU kit |
| [Mu-Silicium](https://github.com/Project-Silicium/Mu-Silicium) | Upstream UEFI platform (`Platforms/Lenovo/9707fPkg`, `Resources/DTBs/9707f.dtb`) |

Porting record: [`porting.toml`](porting.toml) — verified by `porting-record.py check` (13/13 structured areas checked).
Hardware verification log: [`docs/b513-hardware-verification.md`](docs/b513-hardware-verification.md).

## Current State (`b513`, Device-Verified)

**Boots full iPadOS 17.7.11 (`21H461`) desktop on `slot b` while preserving stock Android on `slot a` (128 GiB UFS dual-boot with 24 GiB Data carve-out).**

| Subsystem | Status | Notes |
| --- | --- | --- |
| Boot / Dual-Boot | ✅ Working | `boot_b` (`header_version=2`, ~65.8 MiB) via Mu-Silicium UEFI + DarwinBoot; `slot a` Android untouched |
| CPU / SMP / Thermal | ✅ Working | 8× Kryo 585 cores online, SGI IPIs, `cpufreq=3` (1804/2419/3187 MHz), `pmgr=2` |
| Storage (UFS) | ✅ Working | Native SM8250 UFS (`ShengUfs`) + persistent 24 GiB APFS Data carve-out (`sheng-data-persist=2`) |
| Display & Backlight | ✅ Working | 8.8" 2560×1600 120 Hz Novatek NT36523 LCD (`dpu-scanout=2`, `vsync=120`), external backlight (`BL700`) |
| GPU (Adreno 650) | ✅ Working | Turnip + NativeAdrenoMetal (`NativeSandboxGrantProcess="*"`); coalesced 120 Hz landscape rotation (**84.0% 120 Hz**); dynamic weak-owner source slots (zero flicker); legacy MTLB/AIR shader support (**Douyin / Safari video playback working**) |
| Touch & Buttons | ✅ Working | Novatek SPI multitouch (`touch=4`, `touch-hid=1`) + power/volume keys (`BTN700`) |
| Wi-Fi & Bluetooth | ✅ Working | QCA6390 Wi-Fi (`ath11k`, internet verified) + QCA6390 Bluetooth (`bluetooth=1`, `bluetoothd` + `BlueTool` active) |
| Audio | ✅ Working | Qualcomm ADSP + CS35L45 speakers (`ShengAudio.driver`) |
| Battery & Power | ✅ Working | `BAT700` gauge (percentage, voltage, current, temperature, charging state) |
| USB Diagnostics | ✅ Working | USB CDC-ACM telemetry & remote control (`qcom-usb-debug=1`, `qcom-usb-ctl=1`) |

## Proprietary Firmware

Per UniXNU policy, proprietary vendor firmware blobs (Novatek touch firmware, QCA6390 Wi-Fi/BT firmware, ADSP/CS35L45 audio firmware, Apple IPSW/trust caches) are **not** committed to this repository. See [`proprietary-files.txt`](proprietary-files.txt) for required inputs extracted from the device.

## Build & Flash

```sh
git clone https://github.com/UniXNU/UniXNU
cd UniXNU
./unixnu defconfig tb9707f_defconfig -D ../UniXNU-tb9707f
./unixnu fetch -D ../UniXNU-tb9707f
./unixnu build kernel payload -D ../UniXNU-tb9707f \
  --uefi ../uefi-tb9707f \
  --unique-chip-id <YOUR_CHIP_ID> \
  --data-ramdisk <DATA_SEED.dbr> \
  --trust-cache <TRUST.bin> \
  --gpu-addon <GPU_ADDON.bin>
./unixnu bootimg -D ../UniXNU-tb9707f \
  --uefi ../uefi-tb9707f \
  --dtb ../uefi-tb9707f/Resources/DTBs/9707f.dtb
```

Flash **only** `boot_b` (never overwrite `boot_a` if keeping Android dual-boot):

```sh
fastboot flash boot_b out/tb9707f/ipados-17.7.11-21H461/tb9707f/boot/boot.img
fastboot set_active b
fastboot reboot
```

## License

BSD-2-Clause-Patent. See `LICENSE` in the UniXNU repository.
