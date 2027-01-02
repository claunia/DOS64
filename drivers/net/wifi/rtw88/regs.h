// SPDX-License-Identifier: BSD-3-Clause
/*
 * This file is part of DOS64.
 * Copyright (c) 2018-2019 Realtek Corporation.
 * Copyright (c) 2026-2027 Natalia Portillo.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 * 3. Neither the name of the copyright holder nor the names of its
 *    contributors may be used to endorse or promote products derived from
 *    this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 * A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 * HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */
/**
 * @file regs.h
 * @brief RTW88.SYS: the RTL8821C's registers and their bits.
 *
 * Realtek's definitions from Linux's rtw88 (reg.h, rtw8821c.h, mac.h, main.h, fw.h, phy.h and bf.h; by Realtek,
 * BSD-3-Clause), those the driver uses, with the values rtw88 keeps elsewhere at the end.
 */

#ifndef RTW88_REGS_H
#define RTW88_REGS_H

#include <stdint.h>

#define BIT(n)        (1u << (n))
#define GENMASK(h, l) ((~0u << (l)) & (~0u >> (31 - (h))))

/// From reg.h.
#define REG_SYS_FUNC_EN         0x0002
#define BIT_FEN_PCIEA           BIT(6)
#define BIT_FEN_CPUEN           BIT(2)
#define BIT_FEN_BB_GLB_RST      BIT(1)
#define BIT_FEN_BB_RSTB         BIT(0)
#define REG_SYS_CLK_CTRL        0x0008
#define BIT_CPU_CLK_EN          BIT(14)
#define REG_RSV_CTRL            0x001C
#define BIT_WLMCU_IOIF          BIT(0)
#define REG_RF_CTRL             0x001F
#define BIT_RF_SDM_RSTB         BIT(2)
#define BIT_RF_RSTB             BIT(1)
#define BIT_RF_EN               BIT(0)
#define REG_AFE_CTRL1           0x0024
#define BIT_MAC_CLK_SEL         (BIT(20) | BIT(21))
#define REG_EFUSE_CTRL          0x0030
#define BIT_EF_FLAG             BIT(31)
#define BIT_SHIFT_EF_ADDR       8
#define BIT_MASK_EF_ADDR        0x3ff
#define BIT_MASK_EF_DATA        0xff
#define BITS_EF_ADDR            (BIT_MASK_EF_ADDR << BIT_SHIFT_EF_ADDR)
#define REG_AFE_XTAL_CTRL       0x24
#define REG_AFE_PLL_CTRL        0x28
#define REG_LDO_EFUSE_CTRL      0x0034
#define BIT_MASK_EFUSE_BANK_SEL (BIT(8) | BIT(9))
#define REG_GPIO_MUXCFG         0x0040
#define BIT_FSPI_EN             BIT(19)
#define BIT_PO_BT_PTA_PINS      BIT(9)
#define BIT_BT_PTA_EN           BIT(5)
#define BIT_WLRFE_4_5_EN        BIT(2)
#define REG_LED_CFG             0x004C
#define BIT_LNAON_SEL_EN        BIT(26)
#define BIT_PAPE_SEL_EN         BIT(25)
#define BIT_DPDT_WL_SEL         BIT(24)
#define BIT_DPDT_SEL_EN         BIT(23)
#define REG_PAD_CTRL1           0x0064
#define BIT_PAPE_WLBT_SEL       BIT(29)
#define BIT_LNAON_WLBT_SEL      BIT(28)
#define BIT_BTGP_JTAG_EN        BIT(24)
#define BIT_BTGP_SPI_EN         BIT(20)
#define BIT_LED1DIS             BIT(15)
#define REG_SYS_SDIO_CTRL       0x0070
#define BIT_DBG_GNT_WL_BT       BIT(27)
#define BIT_LTE_MUX_CTRL_PATH   BIT(26)
#define REG_MCUFW_CTRL          0x0080
#define BIT_BOOT_FSPI_EN        BIT(20)
#define BIT_FW_INIT_RDY         BIT(15)
#define BIT_FW_DW_RDY           BIT(14)
#define BIT_CPU_CLK_SEL         (BIT(12) | BIT(13))
#define BIT_RPWM_TOGGLE         BIT(7)
#define BIT_DMEM_CHKSUM_OK      BIT(6)
#define BIT_DMEM_DW_OK          BIT(5)
#define BIT_IMEM_CHKSUM_OK      BIT(4)
#define BIT_IMEM_DW_OK          BIT(3)
#define BIT_MCUFWDL_EN          BIT(0)
#define BIT_CHECK_SUM_OK        (BIT(4) | BIT(6))
#define FW_READY                (BIT_FW_INIT_RDY | BIT_FW_DW_RDY | BIT_IMEM_DW_OK | BIT_DMEM_DW_OK | BIT_CHECK_SUM_OK)
#define FW_READY_MASK           (0xffff & ~BIT_CPU_CLK_SEL)
#define REG_WLRF1               0x00EC
#define REG_WIFI_BT_INFO        0x00AA
#define BIT_BT_INT_EN           BIT(15)
#define REG_SYS_CFG1            0x00F0
#define REG_SYS_STATUS1         0x00F4
#define REG_SYS_CFG2            0x00FC
#define BIT_WLRF1_BBRF_EN       (BIT(24) | BIT(25) | BIT(26))
#define REG_CR                  0x0100
#define BIT_ENSWBCN             BIT(8)
#define BIT_MACRXEN             BIT(7)
#define BIT_MACTXEN             BIT(6)
#define BIT_SCHEDULE_EN         BIT(5)
#define BIT_PROTOCOL_EN         BIT(4)
#define BIT_RXDMA_EN            BIT(3)
#define BIT_TXDMA_EN            BIT(2)
#define BIT_HCI_RXDMA_EN        BIT(1)
#define BIT_HCI_TXDMA_EN        BIT(0)
#define MAC_TRX_ENABLE                                                                                       \
    (BIT_HCI_TXDMA_EN | BIT_HCI_RXDMA_EN | BIT_TXDMA_EN | BIT_RXDMA_EN | BIT_PROTOCOL_EN | BIT_SCHEDULE_EN | \
     BIT_MACTXEN | BIT_MACRXEN)
#define BIT_SHIFT_TXDMA_VOQ_MAP                      4
#define BIT_MASK_TXDMA_VOQ_MAP                       0x3
#define BIT_TXDMA_VOQ_MAP(x)                         (((x) & BIT_MASK_TXDMA_VOQ_MAP) << BIT_SHIFT_TXDMA_VOQ_MAP)
#define BIT_SHIFT_TXDMA_VIQ_MAP                      6
#define BIT_MASK_TXDMA_VIQ_MAP                       0x3
#define BIT_TXDMA_VIQ_MAP(x)                         (((x) & BIT_MASK_TXDMA_VIQ_MAP) << BIT_SHIFT_TXDMA_VIQ_MAP)
#define REG_TXDMA_PQ_MAP                             0x010C
#define BIT_RXDMA_ARBBW_EN                           BIT(0)
#define BIT_RXDMA_AGG_EN                             BIT(2)
#define BIT_SHIFT_TXDMA_BEQ_MAP                      8
#define BIT_MASK_TXDMA_BEQ_MAP                       0x3
#define BIT_TXDMA_BEQ_MAP(x)                         (((x) & BIT_MASK_TXDMA_BEQ_MAP) << BIT_SHIFT_TXDMA_BEQ_MAP)
#define BIT_SHIFT_TXDMA_BKQ_MAP                      10
#define BIT_MASK_TXDMA_BKQ_MAP                       0x3
#define BIT_TXDMA_BKQ_MAP(x)                         (((x) & BIT_MASK_TXDMA_BKQ_MAP) << BIT_SHIFT_TXDMA_BKQ_MAP)
#define BIT_SHIFT_TXDMA_MGQ_MAP                      12
#define BIT_MASK_TXDMA_MGQ_MAP                       0x3
#define BIT_TXDMA_MGQ_MAP(x)                         (((x) & BIT_MASK_TXDMA_MGQ_MAP) << BIT_SHIFT_TXDMA_MGQ_MAP)
#define BIT_SHIFT_TXDMA_HIQ_MAP                      14
#define BIT_MASK_TXDMA_HIQ_MAP                       0x3
#define BIT_TXDMA_HIQ_MAP(x)                         (((x) & BIT_MASK_TXDMA_HIQ_MAP) << BIT_SHIFT_TXDMA_HIQ_MAP)
#define BIT_SHIFT_MAC_CLK_SEL                        20
#define MAC_CLK_HW_DEF_80M                           0
#define MAC_CLK_SPEED                                80
#define REG_TRXFF_BNDY                               0x0114
#define REG_RXFF_BNDY                                0x011C
#define REG_C2HEVT                                   0x01A0
#define REG_HMETFR                                   0x01CC
#define REG_HMEBOX0                                  0x01D0
#define REG_HMEBOX0_EX                               0x01F0
#define REG_FIFOPAGE_CTRL_2                          0x0204
#define BIT_BCN_VALID_V1                             BIT(15)
#define BIT_MASK_BCN_HEAD_1_V1                       0xfff
#define REG_AUTO_LLT_V1                              0x0208
#define BIT_AUTO_INIT_LLT_V1                         BIT(0)
#define BIT_MASK_BLK_DESC_NUM                        GENMASK(7, 4)
#define REG_TXDMA_OFFSET_CHK                         0x020C
#define BIT_DROP_DATA_EN                             BIT(9)
#define REG_TXDMA_STATUS                             0x0210
#define BTI_PAGE_OVF                                 BIT(2)
#define REG_RQPN_CTRL_2                              0x022C
#define BIT_LD_RQPN                                  BIT(31)
#define REG_FIFOPAGE_INFO_1                          0x0230
#define REG_FIFOPAGE_INFO_2                          0x0234
#define REG_FIFOPAGE_INFO_3                          0x0238
#define REG_FIFOPAGE_INFO_4                          0x023C
#define REG_FIFOPAGE_INFO_5                          0x0240
#define REG_H2C_HEAD                                 0x0244
#define REG_H2C_TAIL                                 0x0248
#define REG_H2C_READ_ADDR                            0x024C
#define REG_H2C_INFO                                 0x0254
#define REG_RXDMA_AGG_PG_TH                          0x0280
#define REG_RXDMA_MODE                               0x0290
#define BIT_DMA_MODE                                 BIT(1)
#define BIT_DMA_BURST_CNT                            GENMASK(3, 2)
#define BIT_DMA_BURST_SIZE_64                        2
#define BIT_DMA_BURST_SIZE_512                       1
#define BIT_DMA_BURST_SIZE_1024                      0
#define REG_FWHW_TXQ_CTRL                            0x0420
#define BIT_EN_WR_FREE_TAIL                          BIT(20)
#define REG_BCNQ_BDNY_V1                             0x0424
#define REG_CCK_CHECK                                0x0454
#define BIT_CHECK_CCK_EN                             BIT(7)
#define REG_AMPDU_MAX_TIME_V1                        0x0455
#define REG_BCNQ1_BDNY_V1                            0x0456
#define REG_TX_HANG_CTRL                             0x045E
#define BIT_EN_EOF_V1                                BIT(2)
#define REG_DATA_SC                                  0x0483
#define REG_QUEUE_CTRL                               0x04C6
#define BIT_PTA_WL_TX_EN                             BIT(4)
#define BIT_PTA_EDCCA_EN                             BIT(5)
#define REG_PROT_MODE_CTRL                           0x04C8
#define REG_BAR_MODE_CTRL                            0x04CC
#define REG_PRECNT_CTRL                              0x04E5
#define BIT_EN_PRECNT                                BIT(11)
#define REG_EDCA_VO_PARAM                            0x0500
#define REG_EDCA_VI_PARAM                            0x0504
#define REG_EDCA_BE_PARAM                            0x0508
#define REG_EDCA_BK_PARAM                            0x050C
#define REG_PIFS                                     0x0512
#define REG_SIFS                                     0x0514
#define BIT_SHIFT_SIFS_OFDM_CTX                      8
#define BIT_SHIFT_SIFS_CCK_TRX                       16
#define BIT_SHIFT_SIFS_OFDM_TRX                      24
#define REG_SLOT                                     0x051B
#define REG_TX_PTCL_CTRL                             0x0520
#define BIT_SIFS_BK_EN                               BIT(12)
#define REG_TXPAUSE                                  0x0522
#define REG_TBTT_PROHIBIT                            0x0540
#define BIT_SHIFT_TBTT_HOLD_TIME_AP                  8
#define REG_RD_NAV_NXT                               0x0544
#define REG_BCN_CTRL                                 0x0550
#define BIT_DIS_TSF_UDT                              BIT(4)
#define BIT_EN_BCN_FUNCTION                          BIT(3)
#define REG_DRVERLYINT                               0x0558
#define REG_BCNDMATIM                                0x0559
#define REG_USTIME_TSF                               0x055C
#define REG_RXTSF_OFFSET_CCK                         0x055E
#define REG_TIMER0_SRC_SEL                           0x05B4
#define BIT_TSFT_SEL_TIMER0                          (BIT(4) | BIT(5) | BIT(6))
#define REG_TCR                                      0x0604
#define REG_RCR                                      0x0608
#define BIT_APP_FCS                                  BIT(31)
#define BIT_APP_MIC                                  BIT(30)
#define BIT_APP_ICV                                  BIT(29)
#define BIT_APP_PHYSTS                               BIT(28)
#define BIT_VHT_DACK                                 BIT(26)
#define BIT_PKTCTL_DLEN                              BIT(20)
#define BIT_HTC_LOC_CTRL                             BIT(14)
#define BIT_CBSSID_BCN                               BIT(7)
#define BIT_CBSSID_DATA                              BIT(6)
#define BIT_AB                                       BIT(3)
#define BIT_AM                                       BIT(2)
#define BIT_APM                                      BIT(1)
#define BIT_AAP                                      BIT(0)
#define REG_RX_PKT_LIMIT                             0x060C
#define REG_RX_DRVINFO_SZ                            0x060F
#define REG_USTIME_EDCA                              0x0638
#define REG_ACKTO_CCK                                0x0639
#define REG_WMAC_TRXPTCL_CTL                         0x0668
#define BIT_RFMOD                                    (BIT(7) | BIT(8))
#define REG_WMAC_TRXPTCL_CTL_H                       0x066C
#define REG_RXFLTMAP0                                0x06A0
#define REG_RXFLTMAP1                                0x06A2
#define REG_RXFLTMAP2                                0x06A4
#define REG_BT_COEX_TABLE0                           0x06C0
#define REG_BT_COEX_TABLE1                           0x06C4
#define REG_BT_COEX_BRK_TABLE                        0x06C8
#define REG_BT_COEX_TABLE_H                          0x06CC
#define REG_BT_COEX_V2                               0x0762
#define BIT_GNT_BT_POLARITY                          BIT(12)
#define REG_BT_STAT_CTRL                             0x0778
#define REG_BT_TDMA_TIME                             0x0790
#define BIT_MASK_SAMPLE_RATE                         GENMASK(5, 0)
#define REG_WMAC_OPTION_FUNCTION                     0x07D0
#define REG_RXPSEL                                   0x0808
#define BIT_RX_PSEL_RST                              (BIT(28) | BIT(29))
#define REG_CLKTRK                                   0x0860
#define REG_ADCCLK                                   0x08AC
#define REG_ADC160                                   0x08C4
#define REG_CCK0_FAREPORT                            0x0a2c
#define REG_TXSCALE_A                                0x0c1c
#define REG_RFE_CTRL8                                0x0cb4
#define BIT_MASK_RFE_SEL89                           GENMASK(7, 0)
#define DPDT_CTRL_PIN                                0x77
#define REG_CPU_DMEM_CON                             0x1080
#define BIT_WL_PLATFORM_RST                          BIT(16)
#define BIT_DDMA_EN                                  BIT(8)
#define REG_H2C_PKT_READADDR                         0x10D0
#define REG_H2C_PKT_WRITEADDR                        0x10D4
#define REG_FW_DBG7                                  0x10FC
#define FW_KEY_MASK                                  0xffffff00
#define REG_CR_EXT                                   0x1100
#define REG_DDMA_CH0SA                               0x1200
#define REG_DDMA_CH0DA                               0x1204
#define REG_DDMA_CH0CTRL                             0x1208
#define BIT_DDMACH0_OWN                              BIT(31)
#define BIT_DDMACH0_CHKSUM_EN                        BIT(29)
#define BIT_DDMACH0_CHKSUM_STS                       BIT(27)
#define BIT_DDMACH0_RESET_CHKSUM_STS                 BIT(25)
#define BIT_DDMACH0_CHKSUM_CONT                      BIT(24)
#define BIT_MASK_DDMACH0_DLEN                        0x3ffff
#define REG_H2CQ_CSR                                 0x1330
#define BIT_H2CQ_FULL                                BIT(31)
#define REG_FAST_EDCA_VOVI_SETTING                   0x1448
#define REG_FAST_EDCA_BEBK_SETTING                   0x144C
#define REG_WL2LTECOEX_INDIRECT_ACCESS_CTRL_V1       0x1700
#define REG_WL2LTECOEX_INDIRECT_ACCESS_WRITE_DATA_V1 0x1704
#define REG_WL2LTECOEX_INDIRECT_ACCESS_READ_DATA_V1  0x1708
#define LTECOEX_READY                                BIT(29)
#define LTECOEX_ACCESS_CTRL                          REG_WL2LTECOEX_INDIRECT_ACCESS_CTRL_V1
#define LTECOEX_WRITE_DATA                           REG_WL2LTECOEX_INDIRECT_ACCESS_WRITE_DATA_V1
#define LTECOEX_READ_DATA                            REG_WL2LTECOEX_INDIRECT_ACCESS_READ_DATA_V1
#define RF18_BAND_MASK                               (BIT(16) | BIT(9) | BIT(8))
#define RF18_CHANNEL_MASK                            (MASKBYTE0)
#define RF18_RFSI_MASK                               (BIT(18) | BIT(17))
#define RF_XTALX2                                    0xb8
#define RF_LUTDBG                                    0xdf
#define LTE_COEX_CTRL                                0x38

/// From rtw8821c.h.
#define WLAN_SLOT_TIME             0x09
#define WLAN_PIFS_TIME             0x19
#define WLAN_SIFS_CCK_CONT_TX      0xA
#define WLAN_SIFS_OFDM_CONT_TX     0xE
#define WLAN_SIFS_CCK_TRX          0x10
#define WLAN_SIFS_OFDM_TRX         0x10
#define WLAN_VO_TXOP_LIMIT         0x186
#define WLAN_VI_TXOP_LIMIT         0x3BC
#define WLAN_RDG_NAV               0x05
#define WLAN_TXOP_NAV              0x1B
#define WLAN_CCK_RX_TSF            0x30
#define WLAN_OFDM_RX_TSF           0x30
#define WLAN_TBTT_PROHIBIT         0x04
#define WLAN_TBTT_HOLD_TIME        0x064
#define WLAN_DRV_EARLY_INT         0x04
#define WLAN_BCN_DMA_TIME          0x02
#define WLAN_RX_FILTER0            0xFFFF
#define WLAN_RX_FILTER1            0x0FFF
#define WLAN_RX_FILTER2            0xFFFF
#define WLAN_RCR_CFG               0xE400220E
#define WLAN_RXPKT_MAX_SZ          12288
#define WLAN_RXPKT_MAX_SZ_512      (WLAN_RXPKT_MAX_SZ >> 9)
#define WLAN_AMPDU_MAX_TIME        0x70
#define WLAN_RTS_LEN_TH            0xFF
#define WLAN_RTS_TX_TIME_TH        0x08
#define WLAN_MAX_AGG_PKT_LIMIT     0x20
#define WLAN_RTS_MAX_AGG_PKT_LIMIT 0x20
#define FAST_EDCA_VO_TH            0x06
#define FAST_EDCA_VI_TH            0x06
#define FAST_EDCA_BE_TH            0x06
#define FAST_EDCA_BK_TH            0x06
#define WLAN_BAR_RETRY_LIMIT       0x01
#define WLAN_RA_TRY_RATE_AGG_LIMIT 0x08
#define WLAN_TX_FUNC_CFG1          0x30
#define WLAN_TX_FUNC_CFG2          0x30
#define WLAN_MAC_OPT_NORM_FUNC1    0x98
#define WLAN_MAC_OPT_FUNC2         0xb0810041
#define WLAN_SIFS_CFG                                                              \
    (WLAN_SIFS_CCK_CONT_TX | (WLAN_SIFS_OFDM_CONT_TX << BIT_SHIFT_SIFS_OFDM_CTX) | \
     (WLAN_SIFS_CCK_TRX << BIT_SHIFT_SIFS_CCK_TRX) | (WLAN_SIFS_OFDM_TRX << BIT_SHIFT_SIFS_OFDM_TRX))
#define WLAN_TBTT_TIME         (WLAN_TBTT_PROHIBIT | (WLAN_TBTT_HOLD_TIME << BIT_SHIFT_TBTT_HOLD_TIME_AP))
#define WLAN_NAV_CFG           (WLAN_RDG_NAV | (WLAN_TXOP_NAV << 16))
#define WLAN_RX_TSF_CFG        (WLAN_CCK_RX_TSF | (WLAN_OFDM_RX_TSF) << 8)
#define WLAN_PRE_TXCNT_TIME_TH 0x1E4
#define REG_SYS_CTRL           0x000
#define BIT_FEN_EN             BIT(26)
#define REG_INIRTS_RATE_SEL    0x0480
#define REG_RXCCAMSK           0x814
#define REG_CHFIR              0x8f0
#define REG_ACBB0              0x948
#define REG_ACBBRXFIR          0x94c
#define REG_RXSB               0xa00
#define REG_TXSF2              0xa24
#define REG_TXSF6              0xa28
#define REG_ENTXCCK            0xa80
#define BTG_LNA                0xfc84
#define WLG_LNA                0x7532
#define REG_ENRXCCA            0xa84
#define BTG_CCA                0x0e
#define WLG_CCA                0x12
#define REG_TXFILTER           0xaac
#define REG_TXDFIR             0xc20
#define REG_RFECTL             0xcb8
#define B_BTG_SWITCH           BIT(16)
#define B_CTRL_SWITCH          BIT(18)
#define B_WL_SWITCH            (BIT(20) | BIT(22))
#define B_WLG_SWITCH           BIT(21)
#define B_WLA_SWITCH           BIT(23)
#define REG_DMEM_CTRL          0x1080
#define BIT_WL_RST             BIT(16)
#define BIT_MASK_R_RFE_SEL_15  GENMASK(31, 28)
#define BIT_SDIO_INT           BIT(18)
#define BT_CNT_ENABLE          0x1
#define BIT_BCN_QUEUE          BIT(3)
#define BCN_PRI_EN             0x1
#define REG_CTRL_TYPE          0x67
#define BIT_CTRL_TYPE1         BIT(5)
#define BIT_CTRL_TYPE2         BIT(4)
#define RF18_BAND_2G           (0)
#define RF18_BAND_5G           (BIT(16) | BIT(8))
#define RF18_RFSI_GE           (BIT(17))
#define RF18_RFSI_GT           (BIT(18))
#define RF18_BW_MASK           (BIT(11) | BIT(10))
#define RF18_BW_20M            (BIT(11) | BIT(10))

/// From mac.h.
#define C2H_PKT_BUF        256
#define PHY_STATUS_SIZE    4
#define ILLEGAL_KEY_GROUP  0xFAAAAA00
#define OCPBASE_TXBUF_88XX 0x18780000
#define OCPBASE_DMEM_88XX  0x00200000
#define RSVD_PG_H2CQ_NUM   8

/// From main.h.
#define TX_PAGE_SIZE_SHIFT 7

/// From phy.h.
#define MASKBYTE0 0xff
#define MASKBYTE2 0xff0000
#define MASKLWORD 0x0000ffff

/// From bf.h.
#define REG_SND_PTCL_CTRL       0x0718
#define BIT_DIS_CHK_VHTSIGB_CRC BIT(6)

/// Values rtw88 keeps in its code and its chip's description (rtw8821c_hw_spec, mac80211.c's rtw_vif_port, fw.h,
/// coex.h, phy.c, main.c, sec.h).
#define REG_MACID                 0x0610   ///< Port 0's address.
#define REG_BSSID                 0x0618   ///< Port 0's BSSID.
#define REG_MAR                   0x0620   ///< The multicast hash, 64 bits.
#define BIT_MASK_NETTYPE0         0x30000  ///< Port 0's network type, in REG_CR.
#define RTW_NET_NO_LINK           0
#define RTW_PORT0_AID             0x06A8  ///< Port 0's AID, in its bits 0-10 (rtw_vif_port's aid).
#define BIT_MAC_SEC_EN            BIT(9)  ///< The security engine, in REG_CR (RTW_SEC_ENGINE_EN).
#define RTW_SEC_CMD_REG           0x0670
#define RTW_SEC_WRITE_REG         0x0674
#define RTW_SEC_CONFIG            0x0680
#define RTW_SEC_CAM_ENTRY_SHIFT   3
#define RTW_SEC_CMD_WRITE_ENABLE  BIT(16)
#define RTW_SEC_CMD_POLLING       BIT(31)
#define RTW_MAX_SEC_CAM_NUM       32
#define C2H_HW_FEATURE_REPORT     0x19
#define C2H_HW_FEATURE_DUMP       0xFD
#define COEX_GNT_SET_SW_LOW       0x1
#define COEX_GNT_SET_SW_HIGH      0x3
#define COEX_SCBD_ACTIVE          BIT(0)
#define COEX_SCBD_ONOFF           BIT(1)
#define DIG_CVRG_MIN              0x1C
#define RTW88_DIG_ADDR            0xC50  ///< The initial gain of path A (rtw8821c_dig).
#define RTW88_DIG_MASK            0x7F
#define RTW88_RXFF_SIZE           16384
#define RTW88_USB_TX_AGG_DESC_NUM 3
#define RTW88_SYS_FUNC_EN         0xD8
#define RTW_USB_RPWM              0xFE58  ///< The host's power mode register on USB (rpwm_addr).

#endif  // RTW88_REGS_H