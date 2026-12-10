# boot — STM32F429 双槽 bootloader（骨架）

片内 Flash 1 MB 切成三段，app 只认 Slot A/B，OTA 元数据放 EEPROM 的 `/dev/cfg`。
boot 只用片内资源（不带 FDT/DTB、不带 DTS 解析），启动路径上不碰任何外部存储器。

## 分区

| 槽 | 扇区 | 起始 | 大小 | 说明 |
| --- | --- | --- | --- | --- |
| boot | S0–S3 | `0x08000000` | 64 KB | 本目录镜像，实测 text 3684 / bss 2216 |
| Slot A | S4–S7 | `0x08010000` | 448 KB | app 运行槽（`hal/chip/linker/stm32f429igx_flash.ld` 的 ROM 起点） |
| Slot B | `0x08080000` | S8–S11 | 512 KB | 备份槽，目前无镜像变体 |

S0–S3 是 4 个 16 KB 扇区，S4 是 64 KB，S5–S11 是 128 KB —— 这就是 A 448 KB / B 512 KB 的来源，也是升级时"擦除单位"的边界。

OTA 元数据（EEPROM 里，A/B 双份 + CRC16，格式与 `fml_cfg` 逐字节一致）：

| 键 | id | len | 含义 |
| --- | --- | --- | --- |
| `slot` | 4 | 1 | 目标槽，0=A / 1=B |
| `imglen` | 5 | 4 | 镜像字节数，0 表示"没有元数据" |
| `imghash` | 6 | 4 | 镜像 CRC32（zlib 反射多项式、初值 `0xFFFFFFFF`、结果取反） |
| `btry` | 7 | 1 | 已尝试启动次数，≥3 触发回滚 |

## 启动判定

1. 读两份 cfg，取 seq 大的有效副本；`len == 0` 时只校验向量表（首次刷 app 的现场）。
2. 向量表检查：初始 SP 落 SRAM/CCM、复位向量落槽内、`len ≤ 槽大小`。
3. `len != 0` 时算整段 CRC32 与 `imghash` 比对。
4. 当前槽不过 → 试另一槽（通过则改写 `slot/btry` 落盘）；两槽都不过 → `halt`。
5. `btry >= 3` → 回滚换槽；备份槽也无效则留在原槽（并打日志），`btry` 归零。
6. `btry+1` **先落盘再跳**，然后关 NVIC/SysTick、`SCB->VTOR = base`、`__set_MSP`、跳 `Reset_Handler`。

app 侧 `fml_cfg_init` 在 `bootcnt+1` 的同一次 commit 里把 `btry` 清零 —— 折中说明写在代码注释里：此后 app 自己再崩不会累加 `btry`。

## 构建与刷写

```powershell
$env:PATH = "$PWD\tool\build\win_x86_64\bin;$env:PATH"
python scripts\build\build_boot.py            # 产物 out/boot/stm32f429_boot.{elf,bin,hex,map}
python scripts\build\build_boot.py --flash    # 顺带刷 boot
python scripts\flash\flash.py flash out\user\objects\target\stm32f429_<ver>.elf --probe dap
```

刷 app **必须用 elf**（bin 没有地址，`program` 会落到 `0x0` 把 boot 覆盖掉）。

## 验证会用到的东西

- 串口：boot 日志与 app shell 都在 **COM5（USART3，PC10/PC11）**；`COM6` 是 CH340/USART1，这块板上 J80/J81 跳帽不在时整条链路是死的，别拿它当 boot 日志口。
- CRC 必须覆盖"真正写进 flash 的字节"：`.dtb` 原来用 `.align 4`（16 B）对齐，`.data` 结尾到 `.dtb` 之间留了 8 B 空洞，bin 填 0、flash 是 `0xFF`，host 与 boot 的 CRC 必不相同。现在 `fire_dtb.s` 用 `.align 2`、ld 里 `.dtb` 加 `SUBALIGN(4)`，镜像洞-free。
- 自查口令：`dump_image out/tmp/dump.bin 0x08010000 <imglen>` 后与 bin 逐字节比；`0xE000ED08` 应读成 `0x08010000`。

## 还没做的（别当成已完成）

- 升级接收端：UART YMODEM 或 SD 卡固件包，boot 目前只"选槽 + 校验 + 跳"。
- Slot B 的独立镜像变体：app 含绝对地址，同一镜像不能跨槽直接跑。
- 真正断电用例：现有掉电保持是用 DAP nRESET 代替（RAM 已清空，但供电未断）。
- 坏镜像自愈：两槽都坏时只能重刷旧布局 V351（链接在 `0x08000000`、可独立运行）后 `cfg reset`，再重刷 boot + app。
