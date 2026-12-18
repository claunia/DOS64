# linux-firmware: Realtek's Ethernet firmware

Realtek's microcode for their Ethernet chips, the files of linux-firmware's `rtl_nic` folder that DOS64's Realtek
drivers load (D134). They are installed unmodified in `\DOS64\FIRMWARE\rtl_nic`, with Realtek's licence beside them.

| Item         | Value
|--------------|-------
| Package      | linux-firmware, tag 20261019
| Origin       | https://git.kernel.org/pub/scm/linux/kernel/git/firmware/linux-firmware.git (`rtl_nic/`, `LICENSES/`)
| Copyright    | Realtek Semiconductor Corporation
| Licence      | Redistributable, with the copyright notice: `LICENSES/LICENSE.r8169` (`LicenseRef-LICENSE.r8169`)
| Distribution | With DOS64, unmodified
| Imported     | 2026-12-18

| File                    | Version (WHENCE and header) | SHA-256
|-------------------------|-----------------------------|---------
| `rtl_nic/rtl8125a-3.fw`  | 0.0.1, 2019-08-24           | `3f6c328af0ceff5969c729edf0f535e8bb2a9b9e05d15b6be3199a3e6d421b99`
| `rtl_nic/rtl8125b-2.fw`  | 0.0.2, 2020-07-13           | `529bf1c25c97ff52b401090d00ff89cc22351012336e5a0c9662728a3ee909ef`
| `rtl_nic/rtl8125bp-2.fw` | 0.0.4, 2024-12-18           | `70010caccdb0d87461f26d77a15f86615dc970549126cf17db01a7f43baf5287`
| `rtl_nic/rtl8125d-1.fw`  | 0.0.7, 2024-10-15           | `bc3c82939f02df2f58a17e7354096375001a80a5c1ca3f459c555d5a7d42bf1b`
| `rtl_nic/rtl8125d-2.fw`  | 0.0.4, 2024-12-10           | `c1cb0d358ca985b0d45584612143fd93613d567064702e265bfb370e99c90e35`