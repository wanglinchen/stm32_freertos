#ifndef BSL_ERR_H
#define BSL_ERR_H

typedef enum {
    BSL_OK = 0,
    BSL_ERR_IO = -1,
    BSL_ERR_TIMEOUT = -2,
    BSL_ERR_INVAL = -3,

    /* FDT 头部/块结构的具体失败点；bsl_fdt_init() 原样返回，core 与 led
     * 不再压成 BSL_ERR_INVAL。现场用 g_bsl_last_error 读细分原因。 */
    BSL_ERR_FDT_SHORT = -4,     /* DTB 段短于头部 */
    BSL_ERR_FDT_MAGIC = -5,     /* 魔数不是 d00dfeed */
    BSL_ERR_FDT_TOTAL = -6,     /* totalsize 越界/小于头部 */
    BSL_ERR_FDT_VERSION = -7,   /* version < 17 */
    BSL_ERR_FDT_STRUCT = -8,    /* 结构块越界/未对齐/末尾不是 FDT_END */
    BSL_ERR_FDT_STRINGS = -9,   /* 字符串块越界/未对齐/末尾不是 NUL */
    BSL_ERR_FDT_LAYOUT = -10,   /* 结构块与字符串块重叠/顺序不合法 */

    BSL_ERR_LED_NODE = -11,     /* leds 节点/子节点名/数量不符合契约 */
    BSL_ERR_LED_GPIO = -12,     /* gpios/phandle/端口/引脚解析失败 */
    BSL_ERR_LED_NOT_READY = -13,/* 未初始化就调用 bsl_led_handle_set_level */
    BSL_ERR_LED_PWM = -14,      /* timer/phandle/频率/通道/定时器初始化失败 */

    BSL_ERR_KEY_NODE = -15,     /* keys 节点/子节点名/数量不符合契约 */
    BSL_ERR_KEY_GPIO = -16,     /* gpios/phandle/端口/引脚/极性解析失败 */
    BSL_ERR_KEY_NOT_READY = -17,/* 未初始化就调用 bsl_key_read */

    BSL_ERR_BEEP_NODE = -18,    /* beep 节点缺失/重复 */
    BSL_ERR_BEEP_GPIO = -19,    /* gpios/phandle/端口/引脚解析失败 */
    BSL_ERR_BEEP_NOT_READY = -20,/* 未初始化就调用 bsl_beep_set */

    BSL_ERR_TPAD_NODE = -21,    /* tpad 节点/通道/放电时间不符合契约 */
    BSL_ERR_TPAD_GPIO = -22,    /* gpios/timer phandle/端口/引脚解析失败 */
    BSL_ERR_TPAD_TIMEOUT = -23, /* 放电或捕获超时：焊盘开路/短路/时基没跑 */
    BSL_ERR_TPAD_NOT_READY = -24,/* 未初始化就采样 */
    BSL_ERR_TPAD_RANGE = -25,   /* 基线落在合理窗口外：跳帽未盖/焊盘开路/时基错 */

    BSL_ERR_I2C_NODE = -26,     /* i2c 节点缺失，或 scl-gpios/sda-gpios 不是 3 cell */
    BSL_ERR_I2C_GPIO = -27,     /* gpios/phandle/端口/引脚解析失败 */
    BSL_ERR_I2C_NACK = -28,     /* 地址或数据阶段从机没有回 ACK：器件不存在或地址错 */
    BSL_ERR_I2C_BUS = -29,      /* 起始条件时 SCL/SDA 不为高：总线被从机拉死 */
    BSL_ERR_I2C_NOT_READY = -30,/* 未初始化就收发 */

    BSL_ERR_EEPROM_NODE = -31,  /* eeprom 节点缺失，或 reg 不是 7 位地址 */
    BSL_ERR_EEPROM_RANGE = -32, /* 读写越界（offset+len 超过容量） */
    BSL_ERR_EEPROM_NOT_READY = -33,

    BSL_ERR_CLOCK_NODE = -34,   /* clocks 节点缺失，或 hse/lse 属性缺失、值为 0 */
    BSL_ERR_CLOCK_HSE = -35,    /* DTS hse-frequency 与 HAL 的 HSE_VALUE 不一致 */
    BSL_ERR_CLOCK_LSE = -36,    /* DTS lse-frequency 与 HAL 的 LSE_VALUE 不一致 */
    BSL_ERR_MPU_NODE = -37,     /* mpu6050 节点缺失，或 reg 不是 7 位地址 */
    BSL_ERR_MPU_ID = -38,       /* WHO_AM_I 不是 0x68：焊的是别的片子或地址错 */
    BSL_ERR_MPU_NOT_READY = -39,/* 未初始化就读写寄存器 */
    BSL_ERR_MPU_IO = -40,       /* 取不到 I2C 总线（bus-index 越界或 DTB 无该节点） */
    BSL_ERR_HMC_NODE = -41,     /* hmc5883l 节点缺失，或 reg 不是 7 位地址 */
    BSL_ERR_HMC_ID = -42,       /* 0x0A..0x0C 拼不出 "H43"：0x1E 上是别的片子 */
    BSL_ERR_HMC_NOT_READY = -43,/* 未初始化就读寄存器 */
    BSL_ERR_HMC_IO = -44,       /* 取不到 I2C 总线（bus-index 越界或 DTB 无该节点） */
    BSL_ERR_AP_NODE = -45,      /* ap3216c 节点缺失，或 reg 不是 7 位地址 */
    BSL_ERR_AP_NOT_READY = -46, /* 未初始化就读样本 */
    BSL_ERR_AP_IO = -47,        /* 取不到 I2C 总线（bus-index 越界或 DTB 无该节点） */
    BSL_ERR_SPI_NODE = -48,     /* spi 节点缺失，或四根 gpios 不全 */
    BSL_ERR_SPI_GPIO = -49,     /* gpios 里的端口/pin 解析不出来（pin>15 或端口不在 A–K） */
    BSL_ERR_SPI_NOT_READY = -50,/* 未初始化就收发 */
    BSL_ERR_SPI_BUS = -51,      /* 取不到 SPI 总线（bus-index 越界或 DTB 无该节点） */
    BSL_ERR_NOR_NODE = -52,     /* spi-flash 节点缺失，或 reg/size 不合法 */
    BSL_ERR_NOR_ID = -53,       /* JEDEC ID 厂商码或容量码不是这颗片子 */
    BSL_ERR_NOR_NOT_READY = -54,/* 未初始化就读状态/数据 */
    BSL_ERR_NOR_TIMEOUT = -55,  /* 轮询 BUSY 位超时（擦写没在预期时间内完成） */
    BSL_ERR_WM_NODE = -56,      /* wm8978 节点缺失，或 reg 不是 7 位地址 */
    BSL_ERR_WM_ID = -57,        /* R4 写回读不一致：0x1A 上不是 WM8978 */
    BSL_ERR_WM_NOT_READY = -58, /* 未初始化就读写寄存器 */
    BSL_ERR_WM_IO = -59,        /* 取不到 I2C 总线（bus-index 越界或 DTB 无该节点） */
    BSL_ERR_CAN_NODE = -60,     /* can 节点缺失，或 reg 没给控制器基址 */
    BSL_ERR_CAN_GPIO = -61,     /* rx-gpios / tx-gpios 解析失败 */
    BSL_ERR_CAN_TIMEOUT = -62,  /* 等 INAK / RQCP 超时 */
    BSL_ERR_CAN_NOT_READY = -63,/* 未初始化就收发 */
    BSL_ERR_CAN_BITRATE = -64,  /* 没有任何 tq 组合能整除 APB1：波特率配不出来 */
    BSL_ERR_CAN_BUSY = -65,     /* 三个发送邮箱全满，帧发不出去 */
    BSL_ERR_CAN_EMPTY = -66,    /* 接收 FIFO0 为空（不算错误，是"现在没有"） */
    BSL_ERR_RS232_NODE = -67,   /* rs232 节点缺失，或 reg/引脚与 J59/J70 事实不符 */
    BSL_ERR_RS232_NOT_READY = -68,/* 未初始化就收发或自检 */
    BSL_ERR_RS232_ECHO = -69,   /* HDSEL 回环：发得出去但收不回（或收回的字节不对） */
    BSL_ERR_SDRAM_NODE = -70,   /* sdram 节点缺失，或 reg 没给基址/容量 */
    BSL_ERR_SDRAM_PINS = -71,   /* 引脚组解析失败或数量不足（一组都没配上） */
    BSL_ERR_SDRAM_GEOMETRY = -72, /* 行/列/体/位宽/时钟分频超出控制器支持的范围 */
    BSL_ERR_SDRAM_TIMEOUT = -73,/* 等 SDCMR.BUSY 回落超时（命令序列没执行完） */
    BSL_ERR_SDRAM_PATTERN = -74,/* 写读图案不一致：颗粒不在、地址线粘连或数据线开路 */

    BSL_ERR_SD_NODE = -75,      /* sdio 节点缺失，或 reg/引脚解析失败 */
    BSL_ERR_SD_NO_CARD = -76,   /* CMD0/ACMD41 阶段没有卡应答（卡槽空或卡不认电压） */
    BSL_ERR_SD_CMD = -77,       /* 有卡但命令超时 / 响应非法（RCA=0 也归这里） */
    BSL_ERR_SD_CRC = -78,       /* 命令响应 CRC 错：命令线噪声或时序不对 */
    BSL_ERR_SD_DATA = -79,      /* 数据阶段 DCRCFAIL / DTIMEOUT / RXOVERR / STBITERR */

    BSL_ERR_RS485_NODE = -80,   /* rs485 节点缺失/status 非 okay，或 reg、引脚、DE 与 PB8 事实不符 */
    BSL_ERR_RS485_NOT_READY = -81,/* 未初始化就收发或自检 */
    BSL_ERR_RS485_TX = -82,     /* 发送阶段 TXE 卡死或 TC 等不到（线上波形没有发完） */

    BSL_ERR_ETH_NODE = -83,     /* eth 节点缺失或 reg 不是 0x40028000 */
    BSL_ERR_ETH_PHY = -84,      /* MDIO 上 0x00/0x01 都读不到 LAN8720A 的 ID */
    BSL_ERR_ETH_NOT_READY = -85,/* 未初始化就读链路/速率或自检 */

    BSL_ERR_USB_NODE = -86,     /* usb 节点缺失或 reg 不是 0x40040000（OTG_HS） */
    BSL_ERR_USB_CORE = -87,     /* 核心软复位等不到 AHBIDL，或读回不是 FS 串行设备模式 */
    BSL_ERR_USB_NOT_READY = -88,/* 未初始化就读连接状态或自检 */

    /* -89..-94 曾分配给 LCD（LTDC）。驱动已于 2026-12-09 整体删除，号段保留不重用，
     * 免得以后翻日志时旧记录里的 -89..-94 撞上新含义。 */

    BSL_ERR_RS232_DISABLED = -95, /* DTS status="disabled"：PC7 让给液晶 G6 */

    /* NAND（W29N01，FMC Bank3）。本板 dts 里 status="disabled"（与 SDRAM
     * 共用整条 FMC 数据/地址总线），驱动只做到"节点 okay 才碰 FMC"。 */
    BSL_ERR_NAND_NODE = -96,      /* nand 节点缺失，或 status 非 okay */
    BSL_ERR_NAND_PINS = -97,      /* DTB 没给全 data/cle/ale/ce/re/we 引脚组 */
    BSL_ERR_NAND_ID = -98,        /* Read ID 厂商码不是 0x2C：片子没接上或 ALE/CLE 反 */
    BSL_ERR_NAND_TIMEOUT = -99,   /* 状态字 bit6 一直不就绪：R/B 没回来 */
    BSL_ERR_NAND_PROGRAM = -100,  /* 擦/写结束状态 bit0=1：该块已坏或页未擦除 */
    BSL_ERR_NAND_NOT_READY = -101,/* 未 init 就读写 */
BSL_ERR_WIFI_NODE = -102,     /* DTS 里没有 brcm,bcm43362 节点 */
BSL_ERR_WIFI_BUS = -103,      /* SDIO 总线/枚举过程出错 */
} bsl_err_t;

#endif