# TF-A for DSM on MediaTek Filogic

This is the `dsm-on-filogic` branch of
[onlyfly34/arm-trusted-firmware](https://github.com/onlyfly34/arm-trusted-firmware).
It builds the BL2 and BL31 boot stages for running Synology DSM on Banana Pi
boards based on MediaTek Filogic SoCs (MT7986, MT7987 and MT7988).

The upstream TF-A documentation is still in [readme.rst](readme.rst) and
[docs/](docs/). This file covers only the boards below.

| SoC | Boards |
|---|---|
| [MT7986](#mt7986) | [BPI-R3](#bpi-r3), [BPI-R3 Mini](#bpi-r3-mini) |
| [MT7987](#mt7987) | [BPI-R4 Lite](#bpi-r4-lite) |
| [MT7988](#mt7988) | [BPI-R4](#bpi-r4), [BPI-R4 Pro 4E](#bpi-r4-pro-4e), [BPI-R4 Pro 8X](#bpi-r4-pro-8x) |

## Branches

| Branch | Content |
|---|---|
| `mtksoc` | Unmodified mirror of [mtk-openwrt/arm-trusted-firmware](https://github.com/mtk-openwrt/arm-trusted-firmware) `mtksoc` |
| `dsm-on-filogic` | `mtksoc` plus the DSM port changes (so far only this README) |

MediaTek rebases `mtksoc` from time to time and keeps the old state in
`mtksoc-YYYYMMDD` branches. When that happens, our changes are rebased onto the
new `mtksoc`, so `dsm-on-filogic` can move without a fast-forward. Every
version that has been flashed to a board gets a tag.

The flash build settings below are the same as in OpenWrt's
`package/boot/arm-trusted-firmware-mediatek`, which builds the same `mtksoc`
commit. Where this file differs from OpenWrt, it says so.

## Before you build

You need:

- An AArch64 cross toolchain, for example `aarch64-linux-gnu-` from your
  distribution, or the OpenWrt toolchain `aarch64-openwrt-linux-musl-`.
- A Linux build host (x86_64, i686 or aarch64; the in-tree `bromimage` tool
  that makes `bl2.img` only runs there) with `make`, `gcc`, `dtc` and the
  OpenSSL development package (for example `libssl-dev`; `fiptool` links
  against libcrypto). Install `xz` too if you use `BL2_COMPRESS=1` or
  `FIP_COMPRESS=1`. Pass `DTC=/path/to/dtc` if `dtc` is not in `PATH`.
- For each flash build, a U-Boot binary (`u-boot.bin`) built for that board
  **and that boot device**. U-Boot is configured per boot device (environment
  location, partitions), just as OpenWrt builds `…-snand`, `…-emmc`,
  `…-sdmmc` and `…-nor` U-Boot variants. The commands below pass it as
  `BL33=$UBOOT_SNAND`, `$UBOOT_NOR`, `$UBOOT_EMMC` or `$UBOOT_SD`.

Set these once in the shell:

```sh
git clone -b dsm-on-filogic https://github.com/onlyfly34/arm-trusted-firmware.git
cd arm-trusted-firmware

export CROSS_COMPILE=aarch64-linux-gnu-
# Same flags as OpenWrt passes. They have no effect on MT7986/MT7987/MT7988
# at this commit; they are kept so the command lines match OpenWrt's.
COMMON="HAVE_DRAM_OBJ_FILE=yes BOARD_BGA=1"

# U-Boot for this board, one per boot device (set only the ones you build)
UBOOT_SNAND=/path/to/u-boot-snand.bin
UBOOT_NOR=/path/to/u-boot-nor.bin
UBOOT_EMMC=/path/to/u-boot-emmc.bin
UBOOT_SD=/path/to/u-boot-sd.bin
```

Each build writes to `<BUILD_BASE>/<PLAT>/release/`. For example,
`BUILD_BASE=build/bpi-r3-ram PLAT=mt7986` writes to
`build/bpi-r3-ram/mt7986/release/`.

| File | From | Use |
|---|---|---|
| `bl2.bin` | recovery build (`…-ram`) | BL2 sent over UART by `mtk_uartboot` |
| `bl2.img` | flash build | BL2 with the boot ROM header, written to flash |
| `fip.bin` | flash build | BL31 and U-Boot, written to flash; also sent over UART during recovery |

A flash build directory also contains a `bl2.bin`. That one is only the
payload of `bl2.img`; it is not a RAM-boot BL2. For UART recovery, take
`bl2.bin` from a `…-ram` directory only.

### Recovery image (UART boot)

A recovery image brings up a board whose flash is empty or broken. The boot ROM
loads BL2 into RAM over the debug UART, and BL2 then loads `fip.bin` over the
same UART. Nothing is read from flash.

Use [mtk_uartboot](https://github.com/981213/mtk_uartboot), for example on a
BPI-R3 that will boot from SPI-NAND:

```sh
mtk_uartboot -s /dev/ttyUSB0 --aarch64 \
    -p build/bpi-r3-ram/mt7986/release/bl2.bin \
    -f build/bpi-r3-snand/mt7986/release/fip.bin
# then power on the board
```

- `-p` is the board's recovery build (`BOOT_DEVICE=ram`).
- `-f` is the `fip.bin` from the board's flash build for the boot device you
  are going to write. Do not build a FIP with `BOOT_DEVICE=ram`: that build
  compiles a different BL31.
- When U-Boot is running, write `bl2.img` and `fip.bin` to the places in the
  [flash image table](#flash-image-burn-in) with U-Boot's commands for that
  device (`mtd`/`ubi` for SPI-NAND, `mtd` or `sf` for SPI-NOR, `mmc` for eMMC
  and SD). The UBI volume or GPT partition named `fip` must already exist.

If loading over UART is too slow, add `BL2_COMPRESS=1` to the recovery build
and send `bl2-sfx.bin` instead of `bl2.bin`.

### Flash image (burn-in)

A flash image is the BL2 and FIP that stay on the board and run at every
power-on. Build one for each boot device that the board can start from. The
boot device is selected by the board's boot switch.

| Boot device | `BOOT_DEVICE` | Where `bl2.img` goes | Where `fip.bin` goes |
|---|---|---|---|
| SPI-NAND (UBI) | `spim-nand UBI=1` | start of the NAND (`bl2` area, below 0x200000) | UBI volume `fip`; UBI starts at 0x200000 |
| SPI-NOR | `nor` | offset 0 | offset 0x100000 (MT7986), 0x250000 (MT7987, see [BPI-R4 Lite](#bpi-r4-lite)) |
| eMMC | `emmc` | `boot0` hardware partition, offset 0 | GPT partition named `fip` |
| SD card | `sdmmc` | offset 0x4400 (17 KiB, after the GPT) | GPT partition named `fip` |

Keep the production BL2 and FIP uncompressed. Use `FIP_COMPRESS=1` only when
the flash partition is too small; the compressed `fip.bin` is then also the one
to send during UART recovery.

To get byte-identical rebuilds, fix both build strings, for example
`BUILD_STRING=dsm-on-filogic BUILD_MESSAGE_TIMESTAMP='"2026-11-27"'`.
Otherwise the `Built :` time stamp differs between builds, and the version
string (from `git describe --always --dirty --tags`) changes when a commit is
tagged or the tree has local changes.

---

## MT7986

All MT7986 boards here use DDR4: `PLAT=mt7986 DRAM_USE_DDR4=1`.

### BPI-R3

Boot devices: SPI-NOR, SPI-NAND, eMMC and SD card.

#### Build the recovery image

```sh
make $COMMON PLAT=mt7986 DRAM_USE_DDR4=1 BOOT_DEVICE=ram RAM_BOOT_UART_DL=1 \
     BUILD_BASE=build/bpi-r3-ram bl2
```

Then follow [Recovery image (UART boot)](#recovery-image-uart-boot) with a
`fip.bin` from the flash builds below.

#### Build the flash image

```sh
# SPI-NAND (UBI)
make $COMMON PLAT=mt7986 DRAM_USE_DDR4=1 BOOT_DEVICE=spim-nand UBI=1 \
     BL33=$UBOOT_SNAND BUILD_BASE=build/bpi-r3-snand bl2 fip
# SPI-NOR
make $COMMON PLAT=mt7986 DRAM_USE_DDR4=1 BOOT_DEVICE=nor \
     BL33=$UBOOT_NOR BUILD_BASE=build/bpi-r3-nor bl2 fip
# eMMC
make $COMMON PLAT=mt7986 DRAM_USE_DDR4=1 BOOT_DEVICE=emmc \
     BL33=$UBOOT_EMMC BUILD_BASE=build/bpi-r3-emmc bl2 fip
# SD card
make $COMMON PLAT=mt7986 DRAM_USE_DDR4=1 BOOT_DEVICE=sdmmc \
     BL33=$UBOOT_SD BUILD_BASE=build/bpi-r3-sd bl2 fip
```

### BPI-R3 Mini

Boot devices: SPI-NAND and eMMC. The BL2 is the same as on the BPI-R3; only
U-Boot is different.

#### Build the recovery image

```sh
make $COMMON PLAT=mt7986 DRAM_USE_DDR4=1 BOOT_DEVICE=ram RAM_BOOT_UART_DL=1 \
     BUILD_BASE=build/bpi-r3-mini-ram bl2
```

Then follow [Recovery image (UART boot)](#recovery-image-uart-boot) with a
`fip.bin` from the flash builds below.

#### Build the flash image

```sh
# SPI-NAND (UBI)
make $COMMON PLAT=mt7986 DRAM_USE_DDR4=1 BOOT_DEVICE=spim-nand UBI=1 \
     BL33=$UBOOT_SNAND BUILD_BASE=build/bpi-r3-mini-snand bl2 fip
# eMMC
make $COMMON PLAT=mt7986 DRAM_USE_DDR4=1 BOOT_DEVICE=emmc \
     BL33=$UBOOT_EMMC BUILD_BASE=build/bpi-r3-mini-emmc bl2 fip
```

---

## MT7987

`PLAT=mt7987`. No DRAM option is needed; OpenWrt builds the BPI-R4 Lite BL2
without one.

### BPI-R4 Lite

Boot devices: SPI-NOR, SPI-NAND, eMMC and SD card.

- The SPI-NAND is on SPI2 (`spi@11009800`), so the SPI-NAND build adds
  `SPIM_NAND_PREFER_SPI2=1`. BL2 then tries SPI2 first and falls back to SPI0.
- **SPI-NOR:** BL2 built with the default settings, as OpenWrt does, reads the
  FIP at 0x250000. OpenWrt's BPI-R4 Lite U-Boot and Linux, however, have the
  `fip` partition at 0x100000 (size 0x80000), and 0x250000 lies inside their
  `recovery` partition. If you write the FIP with U-Boot's `fip` partition,
  build BL2 with `OVERRIDE_FIP_BASE=0x100000 OVERRIDE_FIP_SIZE=0x80000` (both
  are needed). Neither setup has been tested on hardware here.

#### Build the recovery image

```sh
make $COMMON PLAT=mt7987 BOOT_DEVICE=ram RAM_BOOT_UART_DL=1 \
     BUILD_BASE=build/bpi-r4-lite-ram bl2
```

Then follow [Recovery image (UART boot)](#recovery-image-uart-boot) with a
`fip.bin` from the flash builds below.

#### Build the flash image

```sh
# SPI-NAND (UBI, on SPI2)
make $COMMON PLAT=mt7987 BOOT_DEVICE=spim-nand UBI=1 SPIM_NAND_PREFER_SPI2=1 \
     BL33=$UBOOT_SNAND BUILD_BASE=build/bpi-r4-lite-snand bl2 fip
# SPI-NOR (FIP at 0x250000; see the note above)
make $COMMON PLAT=mt7987 BOOT_DEVICE=nor \
     BL33=$UBOOT_NOR BUILD_BASE=build/bpi-r4-lite-nor bl2 fip
# eMMC
make $COMMON PLAT=mt7987 BOOT_DEVICE=emmc \
     BL33=$UBOOT_EMMC BUILD_BASE=build/bpi-r4-lite-emmc bl2 fip
# SD card
make $COMMON PLAT=mt7987 BOOT_DEVICE=sdmmc \
     BL33=$UBOOT_SD BUILD_BASE=build/bpi-r4-lite-sd bl2 fip
```

---

## MT7988

`PLAT=mt7988 DRAM_USE_COMB=1`. Boards with 8 GB of DRAM also need
`DDR4_4BG_MODE=1` (OpenWrt's `-4bg` BL2 variants). Use it only on 8 GB
boards.

| Board | DRAM | DRAM options |
|---|---|---|
| BPI-R4 (4 GB) | 4 GB | `DRAM_USE_COMB=1` |
| BPI-R4 (8 GB) | 8 GB | `DRAM_USE_COMB=1 DDR4_4BG_MODE=1` |
| BPI-R4 Pro 4E | 4 GB | `DRAM_USE_COMB=1` |
| BPI-R4 Pro 8X | 8 GB | `DRAM_USE_COMB=1 DDR4_4BG_MODE=1` |

All MT7988 boards here boot from SPI-NAND, eMMC or SD card.

The 8 GB recovery builds below add `DDR4_4BG_MODE=1`. OpenWrt has no such RAM
variant: it only ships `mt7988-ram-comb`, without `DDR4_4BG_MODE`. The 8 GB
recovery build is the one used for UART recovery of the BPI-R4 Pro 8X in this
project.

### BPI-R4

#### Build the recovery image

```sh
# 4 GB
make $COMMON PLAT=mt7988 DRAM_USE_COMB=1 BOOT_DEVICE=ram RAM_BOOT_UART_DL=1 \
     BUILD_BASE=build/bpi-r4-ram bl2
# 8 GB
make $COMMON PLAT=mt7988 DRAM_USE_COMB=1 DDR4_4BG_MODE=1 BOOT_DEVICE=ram RAM_BOOT_UART_DL=1 \
     BUILD_BASE=build/bpi-r4-8g-ram bl2
```

Then follow [Recovery image (UART boot)](#recovery-image-uart-boot) with a
`fip.bin` from the flash builds below.

#### Build the flash image

4 GB board:

```sh
# SPI-NAND (UBI)
make $COMMON PLAT=mt7988 DRAM_USE_COMB=1 BOOT_DEVICE=spim-nand UBI=1 \
     BL33=$UBOOT_SNAND BUILD_BASE=build/bpi-r4-snand bl2 fip
# eMMC
make $COMMON PLAT=mt7988 DRAM_USE_COMB=1 BOOT_DEVICE=emmc \
     BL33=$UBOOT_EMMC BUILD_BASE=build/bpi-r4-emmc bl2 fip
# SD card
make $COMMON PLAT=mt7988 DRAM_USE_COMB=1 BOOT_DEVICE=sdmmc \
     BL33=$UBOOT_SD BUILD_BASE=build/bpi-r4-sd bl2 fip
```

8 GB board:

```sh
# SPI-NAND (UBI)
make $COMMON PLAT=mt7988 DRAM_USE_COMB=1 DDR4_4BG_MODE=1 BOOT_DEVICE=spim-nand UBI=1 \
     BL33=$UBOOT_SNAND BUILD_BASE=build/bpi-r4-8g-snand bl2 fip
# eMMC
make $COMMON PLAT=mt7988 DRAM_USE_COMB=1 DDR4_4BG_MODE=1 BOOT_DEVICE=emmc \
     BL33=$UBOOT_EMMC BUILD_BASE=build/bpi-r4-8g-emmc bl2 fip
# SD card
make $COMMON PLAT=mt7988 DRAM_USE_COMB=1 DDR4_4BG_MODE=1 BOOT_DEVICE=sdmmc \
     BL33=$UBOOT_SD BUILD_BASE=build/bpi-r4-8g-sd bl2 fip
```

### BPI-R4 Pro 4E

4 GB DRAM. Same BL2 as the 4 GB [BPI-R4](#bpi-r4); only U-Boot is different.

#### Build the recovery image

```sh
make $COMMON PLAT=mt7988 DRAM_USE_COMB=1 BOOT_DEVICE=ram RAM_BOOT_UART_DL=1 \
     BUILD_BASE=build/bpi-r4-pro-4e-ram bl2
```

Then follow [Recovery image (UART boot)](#recovery-image-uart-boot) with a
`fip.bin` from the flash builds below.

#### Build the flash image

```sh
# SPI-NAND (UBI)
make $COMMON PLAT=mt7988 DRAM_USE_COMB=1 BOOT_DEVICE=spim-nand UBI=1 \
     BL33=$UBOOT_SNAND BUILD_BASE=build/bpi-r4-pro-4e-snand bl2 fip
# eMMC
make $COMMON PLAT=mt7988 DRAM_USE_COMB=1 BOOT_DEVICE=emmc \
     BL33=$UBOOT_EMMC BUILD_BASE=build/bpi-r4-pro-4e-emmc bl2 fip
# SD card
make $COMMON PLAT=mt7988 DRAM_USE_COMB=1 BOOT_DEVICE=sdmmc \
     BL33=$UBOOT_SD BUILD_BASE=build/bpi-r4-pro-4e-sd bl2 fip
```

### BPI-R4 Pro 8X

8 GB DRAM, so every build adds `DDR4_4BG_MODE=1`. This is the board the DSM
port was first brought up on. Its SPI-NAND BL2 was rebuilt from a git checkout
of the same commit with the SPI-NAND command below plus `USE_MKIMAGE=1
MKIMAGE=…` (see [the mkimage option](#optional-build-bl2img-with-u-boots-mkimage)).
The result matched the BL2 running on the board, apart from the `Built :` time
stamp.

#### Build the recovery image

```sh
make $COMMON PLAT=mt7988 DRAM_USE_COMB=1 DDR4_4BG_MODE=1 BOOT_DEVICE=ram RAM_BOOT_UART_DL=1 \
     BUILD_BASE=build/bpi-r4-pro-8x-ram bl2
```

Then follow [Recovery image (UART boot)](#recovery-image-uart-boot) with a
`fip.bin` from the flash builds below.

#### Build the flash image

```sh
# SPI-NAND (UBI), used by the DSM NAND images
make $COMMON PLAT=mt7988 DRAM_USE_COMB=1 DDR4_4BG_MODE=1 BOOT_DEVICE=spim-nand UBI=1 \
     BL33=$UBOOT_SNAND BUILD_BASE=build/bpi-r4-pro-8x-snand bl2 fip
# eMMC
make $COMMON PLAT=mt7988 DRAM_USE_COMB=1 DDR4_4BG_MODE=1 BOOT_DEVICE=emmc \
     BL33=$UBOOT_EMMC BUILD_BASE=build/bpi-r4-pro-8x-emmc bl2 fip
# SD card
make $COMMON PLAT=mt7988 DRAM_USE_COMB=1 DDR4_4BG_MODE=1 BOOT_DEVICE=sdmmc \
     BL33=$UBOOT_SD BUILD_BASE=build/bpi-r4-pro-8x-sd bl2 fip
```

---

## Optional: build `bl2.img` with U-Boot's mkimage

By default `bl2.img` is made by the in-tree `tools/mediatek/bromimage`. OpenWrt
uses U-Boot's `mkimage` instead. To do the same, add:

```sh
USE_MKIMAGE=1 MKIMAGE=/path/to/u-boot/tools/mkimage
```

Both produce a valid boot ROM header, but the headers are not byte-identical.
