# linux-firmware: Realtek's Ethernet, Wi-Fi and Bluetooth firmware, and Intel's Wi-Fi and Bluetooth firmware

Realtek's microcode for their Ethernet chips, the files of linux-firmware's `rtl_nic` folder that DOS64's Realtek
drivers, RTL8125.SYS and RTL8168.SYS, load (D134). They are installed unmodified in `\DOS64\FIRMWARE\rtl_nic`, with Realtek's licence beside them.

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
| `rtl_nic/rtl8168d-1.fw`  | first format, no version    | `ded779f55b3fc5bb8576b2d2b6c724581c72160b3c2f88e33b42dc6c2c4e70b0`
| `rtl_nic/rtl8168d-2.fw`  | first format, no version    | `35dd68c01a7b24f6e554bd2c0b9cf57cf962a826651f66e75ffcea37cf2c3bb9`
| `rtl_nic/rtl8168e-1.fw`  | first format, no version    | `c38d6818a99336c8e43883bbc136f9fab3b1b470ec0e86c61bf5dac617fe94bd`
| `rtl_nic/rtl8168e-2.fw`  | first format, no version    | `0a489929b270df1533645a75d55ff357fd66e42057aa4e198ab738930de39386`
| `rtl_nic/rtl8168e-3.fw`  | 0.0.4, 2012-03-27           | `1287fdd82ff2f60d75c9970c108b49cfd11456ad3fe29c9666b8539a35777dbf`
| `rtl_nic/rtl8168f-1.fw`  | 0.0.5, 2012-06-18           | `ed3794c651d38b807168c7c49431bb8036922b16766588c520a20287f277615d`
| `rtl_nic/rtl8168f-2.fw`  | 0.0.4, 2012-03-27           | `5586b2093502f7dec762f23091fa90d6d8731e7d873509072ce2eae23ab8ee99`
| `rtl_nic/rtl8168g-2.fw`  | 0.0.1, 2013-02-06           | `f878ec719f78e0b104bc73362a9862611858bec893f58a1b3b289a0a57d71d25`
| `rtl_nic/rtl8168g-3.fw`  | 0.0.1, 2013-04-23           | `e4d5e62b0a5a097af34c7aa3c55f634fd5be2c232e02c6b983ebd7e699cb27e9`
| `rtl_nic/rtl8168h-1.fw`  | 0.0.2, 2015-02-26           | `4ef963690f3a7b25a9bc97fb12c58922c02886699933ed6297636cc15aad9d8d`
| `rtl_nic/rtl8168h-2.fw`  | 0.0.2, 2015-02-26           | `0b4beab008e308f28296c13188ee23edfeff7d865e398a7ade170495c8cec7e6`
| `rtl_nic/rtl8411-1.fw`   | 0.0.3, 2012-06-18           | `e66a3183787c80987e1e36c9f7d4b2c3cd5d976640b83f462702f914febc4b38`
| `rtl_nic/rtl8411-2.fw`   | 0.0.1, 2013-07-08           | `80dbdacba4d5dfee46b6c2b4e433f6f2eeb756d29ad46bf2362ba20c8ec594b1`

## Realtek's Wi-Fi firmware

The 8051 programs of Realtek's RTL8188CUS, RTL8192CU and RTL8188EUS USB Wi-Fi chips, the files of linux-firmware's
`rtlwifi` folder that RTL8XXXU.SYS loads. WHENCE's `rtl8192cu` entry says they come from Realtek's
`rtl8188C_8192C_usb_linux_v4.0.1_6911.20130308` driver: `_A` for UMC's A-cut chips, `_B` for UMC's B-cut chips,
`_TMSC` for TSMC's. Its `rtl8188eu` entry says `rtl8188eufw.bin`, version 28.0, comes from Realtek's driver
`v5.2.2.4_25483.20171222`, extracted from its data statements. They are installed unmodified in
`\DOS64\FIRMWARE\rtlwifi`, with Realtek's licence beside them.

| Item         | Value
|--------------|-------
| Package      | linux-firmware, tag 20261019
| Origin       | https://git.kernel.org/pub/scm/linux/kernel/git/firmware/linux-firmware.git (`rtlwifi/`, `LICENSES/`)
| Copyright    | Realtek Semiconductor Corporation
| Licence      | Redistributable, unmodified, with the copyright notice: `LICENSES/LICENCE.rtlwifi_firmware.txt` (`LicenseRef-LICENCE.rtlwifi_firmware.txt`)
| Distribution | With DOS64, unmodified
| Imported     | 2026-12-21

| File                           | Version (header)         | SHA-256
|--------------------------------|--------------------------|---------
| `rtlwifi/rtl8192cufw_A.bin`    | 88.2, built 12-05 17:11  | `32846065b017c8b1d2d448e8c0ea2f5e741424809be49f2c6a6261339cd0b0cf`
| `rtlwifi/rtl8192cufw_B.bin`    | 88.2, built 12-05 17:10  | `479e5e6732b0e07cfcab4cc190b8c30465c0b7f8c0ed22d742bedd4412cbcf2a`
| `rtlwifi/rtl8192cufw_TMSC.bin` | 88.2, built 12-05 17:12  | `c083f2db36ef33d0ffffc979aba1d40f55fa9dc38dce50f26e0108a21c080286`
| `rtlwifi/rtl8188eufw.bin`      | 28.0, built 05-05 14:27  | `2ff74315287529dec2e50eb57d6e0c97d2116f28ae166773ccdf93b6360000c4`

## Realtek's 802.11ac Wi-Fi firmware

The program of the 3081 CPU of Realtek's RTL8811CU and RTL8821CU USB Wi-Fi chips, the file of linux-firmware's `rtw88`
folder that RTW88.SYS loads. WHENCE's `rtw88` entry gives it with the rest of the folder, under the same licence as
`rtlwifi`'s. It is installed unmodified in `\DOS64\FIRMWARE\rtw88`, with Realtek's licence beside it.

| Item         | Value
|--------------|-------
| Package      | linux-firmware, tag 20261019
| Origin       | https://git.kernel.org/pub/scm/linux/kernel/git/firmware/linux-firmware.git (`rtw88/`, `LICENSES/`)
| Copyright    | Realtek Semiconductor Corporation
| Licence      | Redistributable, unmodified, with the copyright notice: `LICENSES/LICENCE.rtlwifi_firmware.txt` (`LicenseRef-LICENCE.rtlwifi_firmware.txt`)
| Distribution | With DOS64, unmodified
| Imported     | 2026-12-21

| File                    | Version (header)                | SHA-256
|-------------------------|---------------------------------|---------
| `rtw88/rtw8821c_fw.bin` | 24.11.0, built 2022-01-10 15:16 | `2ef409bc418549fcf294061dd0cae1fc22fd9da79b60524950b25de18732f3f0`

## Intel's Wi-Fi firmware

The microcode of Intel's Wi-Fi 6 AX200 and Wi-Fi 6E AX210, the files of linux-firmware's `intel/iwlwifi` folder that
IWX.SYS loads, and the AX210's platform NVM. They are of API 77, the version OpenBSD's iwx(4), which IWX.SYS is ported
from, loads (its `iwx-cc-a0-77`, `iwx-ty-a0-gf-a0-77` and `iwx-so-a0-gf-a0-77`): `cc-a0` for the AX200, `ty-a0-gf-a0` for the
AX210 of the Ty MAC with the GF radio, `so-a0-gf-a0` for the AX210 of the So MAC. They are installed unmodified in `\DOS64\FIRMWARE\iwlwifi`, with Intel's licence beside them.

| Item         | Value
|--------------|-------
| Package      | linux-firmware, tag 20261019
| Origin       | https://git.kernel.org/pub/scm/linux/kernel/git/firmware/linux-firmware.git (`intel/iwlwifi/`, `LICENSES/`)
| Copyright    | Intel Corporation
| Licence      | Redistributable in binary form, unmodified, with the copyright notice; no reverse engineering: `LICENSES/LICENCE.iwlwifi_firmware` (`LicenseRef-LICENCE.iwlwifi_firmware`)
| Distribution | With DOS64, unmodified
| Imported     | 2026-12-21

| File                                        | Version (WHENCE)  | SHA-256
|---------------------------------------------|-------------------|---------
| `intel/iwlwifi/iwlwifi-cc-a0-77.ucode`       | 74.563a6e92.0     | `1866a58a1daee56b120362122d5f7548b443b53d33f2558a7e4407d58fd27dab`
| `intel/iwlwifi/iwlwifi-ty-a0-gf-a0-77.ucode` | 74.f92b5fed.0     | `fd8977dbfacfe50b8a6601479aa9ffd21d01e274e4a9efd13935dd9d667fd45b`
| `intel/iwlwifi/iwlwifi-ty-a0-gf-a0.pnvm`     | none in WHENCE    | `9697e327f8171454b3c19b1ec9449753d5b934d4e91722f469616818a6d477b0`
| `intel/iwlwifi/iwlwifi-so-a0-gf-a0-77.ucode` | 74.f92b5fed.0     | `87590ea9535a8939fddb296bc7622f3a900f28f47b45cb4e435a2a1d5f496ccd`
| `intel/iwlwifi/iwlwifi-so-a0-gf-a0.pnvm`     | none in WHENCE    | `78abe08cf33bc209b96a887c7e3db8855a1d9650edacf849c4fa0d4596bcfac5`

## Intel's Bluetooth firmware

The firmware of the Bluetooth controller of Intel's Wi-Fi 6E AX210, `8087:0032` on USB, and its device configuration
(DDC), the files of linux-firmware's `intel` folder that BTINTEL.SYS loads: the controller's bootloader takes the
`.sfi` through Secure Send and boots it, and the `.ddc`'s settings are written to the firmware once it runs. `0041-0041`
are the CNVi's and the CNVr's tops of the AX210, from which Intel Read Version's TLVs name the files. They are installed
unmodified in `\DOS64\FIRMWARE\intel`, with Intel's licence beside them.

| Item         | Value
|--------------|-------
| Package      | linux-firmware, tag 20261019
| Origin       | https://git.kernel.org/pub/scm/linux/kernel/git/firmware/linux-firmware.git (`intel/`, `LICENSES/`)
| Copyright    | Intel Corporation
| Licence      | Redistributable in binary form, unmodified, with the copyright notice; no reverse engineering: `LICENSES/LICENCE.ibt_firmware` (`LicenseRef-LICENCE.ibt_firmware`)
| Distribution | With DOS64, unmodified
| Imported     | 2026-12-23

| File                       | Version (WHENCE)                           | SHA-256
|----------------------------|--------------------------------------------|---------
| `intel/ibt-0041-0041.sfi`  | BT_Scorpius_S_REL102163_24.80.26362.102163 | `2e5f11ecc302e10dba51e9e07babef1b6d5c2a2359c695f1a23836552271d906`
| `intel/ibt-0041-0041.ddc`  | BT_Scorpius_S_REL102163_24.80.26362.102163 | `fe272982577efdc289cfe3e8bedafca607c0b7d6c9df1aab1880e22ef930d077`

## Realtek's Bluetooth firmware

The patches of the ROMs of Realtek's USB Bluetooth chips, and their config files, the files of linux-firmware's
`rtl_bt` folder that BTRTL.SYS loads: the RTL8761BU of the USB dongles, the Bluetooth of the RTL8821CU, RTL8723DU,
RTL8822CU, RTL8852AU, RTL8852BU, RTL8852CU and RTL8851BU Wi-Fi combinations. Each `_fw` file holds the patches of the
chip's ROM versions, of Realtek's first format (`Realtech`) or its second (`RTBTCore`). Where WHENCE gives a chip's
config file as a link to another chip's, the other's file is installed under the chip's name too: `rtl8723d_config.bin`
is `rtl8821c_config.bin`, and the configs of the RTL8822CU, RTL8851BU, RTL8852AU, RTL8852BU and RTL8852CU are
`rtl8761bu_config.bin`. They are installed unmodified in `\DOS64\FIRMWARE\rtl_bt`, with Realtek's licence beside them.

| Item         | Value
|--------------|-------
| Package      | linux-firmware, tag 20261019
| Origin       | https://git.kernel.org/pub/scm/linux/kernel/git/firmware/linux-firmware.git (`rtl_bt/`, `LICENSES/`)
| Copyright    | Realtek Semiconductor Corporation
| Licence      | Redistributable, unmodified, with the copyright notice: `LICENSES/LICENCE.rtlwifi_firmware.txt` (`LicenseRef-LICENCE.rtlwifi_firmware.txt`)
| Distribution | With DOS64, unmodified
| Imported     | 2026-12-23

| File                          | Format and version (header)   | SHA-256
|-------------------------------|-------------------------------|---------
| `rtl_bt/rtl8723d_fw.bin`      | first, 828a96f1, 3 patches    | `6b70723b2db9b658cd9535fe36f1494b4494699e1ad07920c9356f8bd90d9263`
| `rtl_bt/rtl8761bu_fw.bin`     | first, dfc6d922, 2 patches    | `1d7a9597349ad89344fa16c1913d3e39e9a12e966e417ca16871bc79bbe59edb`
| `rtl_bt/rtl8761bu_config.bin` | config                        | `6c28a3f07c6a30ed208c4b64862a23f02b7d93543ea980edd24df16bab45095f`
| `rtl_bt/rtl8821c_fw.bin`      | first, 75b8f098, 2 patches    | `dfe7ef772d078ec09490c02190a32fcd40b3eaf3b040049d8930eb80e6d5743c`
| `rtl_bt/rtl8821c_config.bin`  | config                        | `292717b0610ce920f66b734c299d349ea59a4c4400044078d8fc65625f17e382`
| `rtl_bt/rtl8822cu_fw.bin`     | second, 6800350162730200      | `bb8b1221b62749baebfa3e60271d6d90b1db5e3a480e3255be82c9fb58fe9577`
| `rtl_bt/rtl8851bu_fw.bin`     | second, 44b23401e84b0200      | `7fcf88c00b2548a5ff157102a35722db5e4be655dab1ce8d9bddb6df85f88f24`
| `rtl_bt/rtl8852au_fw.bin`     | second, 0127350176f70200      | `fb52f72e986d4c96dbf7263650d3766abcbcf10c0a4f23a065ba2c388b19c125`
| `rtl_bt/rtl8852bu_fw.bin`     | second, d6253501f8c30200      | `c2b0d34a4ff8a8ea136993f0dc4ba657522d84231b4094c2a53cda39afc91c57`
| `rtl_bt/rtl8852cu_fw_v2.bin`  | second, 6eb13401498c0100      | `d1314df53b8f4282f9db57a727ba77c180bc6fd05bf2c306e960326a4ef48660`
