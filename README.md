> [!NOTE]
> This is a T1101 fork of `iasnezhkov/android_kernel_ikko_mindone` (same MT6789 SoC,
> Linux 6.18 GKI). The automated `build-kernel.yml` workflow builds the current
> shared MT6789 kernel set. Board-specific DTB/modules still need to be ported
> from the T1101 stock `vendor_boot` before flashing to a T1101 (see `docs/PORTING.md`).

<!-- SPDX-License-Identifier: GPL-2.0 -->
<!-- SPDX-FileCopyrightText: 2026 The LineageOS Project -->

<div align="center">

# Linux 6.18 · iKKO MindOne

**Independent out-of-tree kernel port for the iKKO MindOne over Google's `android17-6.18` GKI core.**

<p>
  <a href="https://github.com/iasnezhkov/android_kernel_ikko_mindone/actions/workflows/lint.yml"><img alt="Lint" src="https://img.shields.io/github/actions/workflow/status/iasnezhkov/android_kernel_ikko_mindone/lint.yml?style=flat-square&label=checks&labelColor=18181b"></a>
  <img alt="GKI" src="https://img.shields.io/badge/GKI-6.18.32%20r15%20(CI%2016990439)-2d4a6b?style=flat-square&labelColor=18181b">
  <img alt="SoC" src="https://img.shields.io/badge/SoC-MT6789%20%2F%20Helio%20G99-27272a?style=flat-square&labelColor=18181b">
  <img alt="Pages" src="https://img.shields.io/badge/arm64-4%20KiB%20Kleaf%20DDK-27272a?style=flat-square&labelColor=18181b">
  <a href="COPYING"><img alt="License" src="https://img.shields.io/badge/license-GPL--2.0-27272a?style=flat-square&labelColor=18181b"></a>
</p>

<p>
  <a href="docs/BUILD.md">Build Guide</a>
  &nbsp;&middot;&nbsp;
  <a href="docs/MODULES.md">Modules &amp; Provenance</a>
  &nbsp;&middot;&nbsp;
  <a href="docs/HARDWARE.md">Hardware</a>
  &nbsp;&middot;&nbsp;
  <a href="docs/PORTING.md">Porting</a>
  &nbsp;&middot;&nbsp;
  <a href="https://github.com/iasnezhkov/android_device_ikko_mindone">LineageOS 24 Tree</a>
</p>

</div>

> [!NOTE]
> Independent, unofficial device-support source release. The forward-port progressed from stock
> **5.10 -> 6.1 -> 6.12 -> 6.18** without vendor support (`android17-6.18` is current;
> `android16-6.12` remains available as the previous line; `android14-6.1` is historical).

## Overview

The MindOne shipped with Linux 5.10. This repository ports its board support to Google's
**`android17-6.18-2026-09_r15` GKI prebuilt**, CI **16990439** (`6.18.32-android17-5`). The shipped
core kernel is Google's binary; device support ships exclusively as loadable Kleaf DDK / platform
modules and paired DTB/DTBO outputs, with zero out-of-tree modifications to the GKI core.

```text
core              @gki_prebuilts//kernel_aarch64
base              android17-6.18-2026-09_r15 (CI 16990439)
mixed build       device DTB/DTBO and in-tree platform modules
Kleaf DDK         out-of-tree device drivers
external imports  Google's abi_symbollist (no private core allowlist)
```

The LineageOS 24 build targets **Android 17**, kernel **FCM 202604**, and a **64-bit-only**
product. Proprietary userspace, firmware, and prebuilt release artifacts are not redistributed here.

## What is in here

| Part | Source or contract |
|---|---|
| Core selection | `@gki_prebuilts//kernel_aarch64`; exact prebuilt images, DDK headers, and module metadata stay paired |
| Device tree | `mindone/dts/`, reconstructed and adapted for the MindOne board (1080x1240 96/60 Hz panel, single flip IMX766) |
| Configuration | `mindone/mindone.fragment` layered over `gki_defconfig` |
| Device modules | `mindone/modules/BUILD.bazel` DDK targets and platform module outputs in `mindone/BUILD.bazel` |
| Normal boot lists | `mindone/vendor_boot.modules.load` (21) and `mindone/vendor_dlkm.modules.load` (191); combined `mindone/modules/modules.load` (212) |
| Recovery list | `mindone/vendor_boot.modules.load.recovery` (107), selected by `modules_recovery_list` |
| Version compat | Kernel-version differences isolated in `mindone/modules/include/mindone/compat-*.h` |
| KMI contract | Google's release `abi_symbollist` and `__kflagstab` export protection; no unsigned import of protected core exports |

The ROM build also stages Google's paired `system_dlkm` modules for the same GKI release
(including USB-network and PPP modules).

## Build and CI

Every push and PR runs `.github/workflows/lint.yml` on `ubuntu-24.04` (source hygiene, path/binary
checks, module inventory verification, GKI pin checks, and host C/Python tests). Release bundles are
built by `.github/workflows/release.yml` using Kleaf DDK over Google's r15 prebuilt (`CI 16990439`),
gating vermagic, load-list completeness, GKI module signatures, and compiled thermal DT contracts
(`thermal-dt-check.py`), writing `SHA256SUMS` + `build-manifest.json`, and attaching SLSA build
provenance (`gh attestation verify mindone-kernel-*.tar.gz --repo iasnezhkov/android_kernel_ikko_mindone`).

<details>
<summary><strong>Local Kleaf build, static gating, and install constraints</strong></summary>

Use an Android Common Kernel workspace pinned to the `manifest.xml` of CI **16990439**, with this
repository at `common` on **`android17-6.18`** and Kleaf prebuilt extension configured per
[docs/BUILD.md](docs/BUILD.md):

```sh
tools/bazel build //common/mindone:mindone //common/mindone:mindone_modules_install
tools/bazel build //common/mindone:mindone_images //common/mindone:mindone_dtbo
```

Before ROM integration, gate the **complete compiled set** against the exact build metadata:
vermagic, `module_layout`, imported symbol CRCs, providers, duplicate built-in drivers, Google's
permitted external imports, and `__kflagstab`.

Integrate the exact prebuilt `Image.gz`, Google's `system_dlkm`, vendor modules, DTB/DTBO, and load
lists into [`android_device_ikko_mindone`](https://github.com/iasnezhkov/android_device_ikko_mindone).
Moving between GKI lines (6.12 -> 6.18) requires a full signed ROM; kernel-only updates work again
within the same GKI release. Never overwrite a mounted `super` partition; keep a verified stock
backup and signed known-good package.

</details>

## Upstream ACK drivers replacing vendor forks

Where the Android Common Kernel already ships a driver for this SoC, it replaces the vendor fork
directly as an in-tree module (`arm_dsu_pmu`, `mediatek-cpufreq-hw`, `thermal-generic-adc`,
`reboot-mode`, `syscon-reboot-mode`, `phy-generic`, `mtk-uart-apdma`, `mtk-sd` with `cqhci`/`mmc_hsq`,
`mtk_wdt`, `pinctrl-paris`, `pinctrl-mtk-common-v2`, `mtk-eint`, and `i2c-dev`).

Drivers lacking MT6789 support in r15 are carried from ACK 6.18 as clean DDK modules with minimal
board additions:

| Subsystem | Module | Key MT6789 / 6.18 work |
|---|---|---|
| **Clocks** | `clk-mtk-ack` + MT6789 data drivers | ACK 6.18 clock core as one module; native `CLK_IS_CRITICAL` + `.sync_state = clk_sync_state` (replacing `clk_bringup.ko` and `clk_disable_unused.ko`); mux update on enable and FHCTL PLL hook. |
| **Power domains** | `mtk-pm-domains` | 15 MT6789 power domains with bus-protection steps and MediaTek's 100 us post-ack settle before clock/isolation release. |
| **PMIC wrap &amp; keys** | `mtk-pmic-wrap`, `mtk_pmic_keys` | MT6789 bank-3 `INT_FLG`/`INT_CLR` (`0x458`/`0x45C`), `!PWRAP_CAP_ARB` guards, corrected MT6358/MT6366 long-press reset bitmasks (`TOP_RST_MISC`), named key IRQs, and `device_init_wakeup`. |
| **Thermal (LVTS)** | `lvts_thermal` | MT6789 manual-RCK v5 calibration, Stage-3 113.5 C hardware protection, virtual `soc_max` zone, full NOIRQ suspend/resume re-init, and `LVTS_CALSCALE` / 32-bit overflow fixes. |
| **USB Type-C** | `tcpci_rt1711h`, `extcon_mtk_usb` | RT1715 on kernel TCPM (5 V sink default), local alert dispatch, DRP toggle recovery, VBUS off on shutdown, PD power-supply backing, and Type-C audio accessory extcon. |
| **BT SCO &amp; pinctrl** | `mtk_btcvsd`, `pinctrl-mt6789` | DT-driven `IRQF_TRIGGER_NONE`, `0xdeadfeed` sleep-guard + `bt_sram_addr` bounds checks, `ktime_get_ns()`, and pure SoC data over ACK pinctrl libraries. |

<details>
<summary><strong>Linux 6.18 runtime fixes &amp; board-specific driver notes</strong></summary>

### Linux 6.18 silent runtime changes fixed on hardware

- V4L2 ioctl handlers receive `NULL` instead of `file->private_data`; JPEG and video codec drivers
  now resolve the handle from `struct file`.
- Synchronized local `rpmsg` endpoint ops (SCP IPI) and `mt6397_chip` struct layouts with the
  running 6.18 GKI binary.
- `of_find_device_by_node(NULL)` returns `NULL`; camera drivers no longer require absent SMI larbs.
- AFE pointer callback returns `0` for front ends without a memory interface.

### Board-specific corrections

- **Camera (`imx766`, `ois_mindone`, `mainaf`):** Single flip IMX766 with DW9800W AF, `0x5A30` OIS
  MCU (100 kHz on I2C4 synced with sensor power), and shared EEPROM across camera IDs 0 and 1
  (500 ms supply hand-off wait, Hall-sensor level orientation, `imx766_4cell` selection, PDAF VC on
  DT `0x31`, accurate 27.8 fps 4:3 reporting).
- **I2C (`i2c_mt65xx`):** Per-target bus rates (10 kHz to 1 MHz Fm+) for up to three 7-bit targets.
- **Audio codec (MT6366):** Upstream `mt6358.c` mixer controls (`Headphone Volume`, stereo `PGA Volume`)
  with ascending gain direction.
- **JPEG &amp; Video (`mtk_jpeg`, `mtk_vcodec_dec_v2`):** Per-job runtime-PM reference counting for
  sleep safety; bitmask free-buffer tracking and clean DMA-BUF teardown on `stop_streaming`.
- **GPU thermal (`mtk_gpufreq_mt6789`):** Registers a `gpufreq` cooling device for Mali r54 without
  dormant MediaTek devfreq code.
- **Charging (`eta6965` &amp; power throttling):** Strict Type-C host budget checks (never HiZ without
  host), s2idle resume deferral, PD/SDP fallback preservation, CV-taper `EN_TERM` gating, and
  low-battery/over-current throttling hooks.
- **Connectivity (`wmt_drv`, `wlan_drv_gen4m_6789`, `pn553`):** Declared DT pinctrl states with
  `-EPROBE_DEFER` guards, 2048 B APF chunk cap + one-way `CMD_ID_PKT_OFLD` SET, and NFC
  flush/power-off deadlock + suspend-wakeup fixes.
- **USB OTG, TEE SPI &amp; DMA-BUF:** `musb_hdrc` `A_SUSPEND` idle-work drain and `UWK_V2` wakeup
  latch clear; `tkcore_drv` owns fingerprint SPI0 directly from DT (removing `spi_mt65xx`);
  `system_heap` exposes `/proc/dma_heap/rss_pid` for Android memtrack.
- **Pruned dead weight:** Removed unused audio DSP, video coprocessor, MML, MMProfile, SLBC,
  dummy Trustonic, C2K bypass, `cpuqos_v3`, `musb_boost`, `flashlights-lm3643`, `mtk_heap_debug`,
  unused AF wrappers (`main2af`/`main3af`/`subaf`/`sub2af`), `spi_mt65xx`, and replaced vendor forks
  of clock core and pinctrl.

</details>

## Wi-Fi firmware pairing

Wi-Fi pairs with the unmodified Samsung A075F `connsys` cohort `WIFI_RAM_CODE_soc2_2_1d_1.bin`
(722,508 bytes, SHA-256 `b01ef53c5baeb56f5c60a910bb074a604b8cb10a16c0f4660b015b813e08e953`).
Use the device tree's [BLOBS.md](https://github.com/iasnezhkov/android_device_ikko_mindone/blob/lineage-24.0/docs/BLOBS.md)
for donor extraction and verification.

## Documentation

| Document | Contents |
|---|---|
| [docs/BUILD.md](docs/BUILD.md) | Kleaf workspace manifest, prebuilt extension, and static module-set verification |
| [docs/MODULES.md](docs/MODULES.md) | Driver provenance, ACK replacements, and load order |
| [docs/HARDWARE.md](docs/HARDWARE.md) | Board hardware inventory (67.06 x 77.00 mm 96/60 Hz panel, flip IMX766, sensors) |
| [docs/PORTING.md](docs/PORTING.md) | Adapting MT6789/MT8781 modules, SCMI/SSPM, and Kleaf DDK layout to related boards |
| [CONTRIBUTING.md](CONTRIBUTING.md) | Coding style and pre-submit checks |

---

See `COPYING`, `LICENSES/`, and individual file headers. Retain upstream MediaTek notices and
applicable dual-license terms when redistributing modified sources; this README does not replace
file-specific licenses.
