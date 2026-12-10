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

## 升级接收端（YMODEM）

上电后 **400 ms 内**在 shell 口收到一个 `Y` 就进升级模式，其余情况正常启动（不阻塞）。

```powershell
python scripts\ota\yota_send.py --reset --port COM5 --bin out\userdebug\objects\target\stm32f429_<ver>.bin
```

- `--reset` 用 CMSIS-DAP 复位，自己补 `Y` 触发；镜像必须是 **Slot B 变体**（`build.py build --slot b`），
  否则链接地址还在 Slot A，跳到 B 会跑飞。
- 协议：头包（文件名 + 字节数）→ ACK → 擦 S8–S11 → `C` → 1..N 个 1024 B 数据包 → EOT → 空包。
  边收边算 CRC32，收完回读 flash 对账，一致才写 `slot=1/imglen/imghash/btry=0` 并直接跳 B。
- 收字节是贴身轮询 RXNE，**收帧期间不许打印**（一帧 131 B 只 11 ms，DR 只有 1 B 深）；
  进度行必须打在 ACK 之前，否则把下一包的包头吃掉。末包按头包 size 截断再按字补齐 `0xFF`。

实测：167992 B 镜像 165 包 / 18.5 s，`verify ok` → `jump base=0x08080000`，app 起来 `uname`=V358、`slot=1`。

## 恢复模式（两槽都坏时的自愈）

两个槽都校验不过时，boot **不再 halt**，而是进入恢复模式：

```
[BOOT] no valid image in either slot, recovery mode
[BOOT] send YMODEM ('Y') to restore slot B
```

此后不限时间地等 'Y'（不是只等 400 ms 的上电窗口），收到就整段接收并写 metadata。
也就是说这时候**不用拆机、不用 DAP**，接串口跑一遍 `yota_send.py` 就能救回来：

```powershell
python scripts\ota\yota_send.py --port COM5 --bin out\userdebug\objects\target\stm32f429_<ver>.bin
```

实测：把 `imghash` 改成 0（A、B 双双校验失败）→ 复位进恢复模式 → 推 V358 → 167992 B 传完
→ `metadata -> slot B` → 直接跳 B，`uname`=V358、`cfg list` 恢复正常 hash。

### 为什么不做"A 槽搬到 B 槽"

两槽基址不同（A=0x08010000 / B=0x08080000），镜像是**按各自槽址链接**的，代码里有大量绝对地址
（向量表、函数指针、字面池）。把 A 的字节原样拷到 B，拷完也跑不起来——要真正可搬运，
得让镜像位置无关（编译加 `-fPIC` 不适用于 Cortex-M 的向量表）或改成"固定执行地址 + 另一槽只做存储"，
那是架构级改动，收益不如"恢复模式"直接。所以自愈走恢复模式这条路。

## 构建 Slot B 镜像

```powershell
python scripts\build\build.py build --fast --slot b
```

`stm32f429igx_flash.ld` 的 ROM 用 `DEFINED(__slot_origin) ? ... : 0x08010000` 兜底，make 里
`SLOT=b` 补两个 `--defsym`（`0x08080000` / `0x00080000`）。一份 ld 带两个槽，不复制第二份。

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

## 真断电验证（已做）

物理断电再上电 3 次后读数：`cfg state` = `ok seq=140 copy=B boot=32`、`cfg list` = `loglevel=3 led=0 bootcnt=32 slot=1 imglen=167992 imghash=1046544997 btry=0`、`uname` = V358，DAP 直读 `0xE000ED08` = `0x08080000`。
即：掉电后 EEPROM 里的双份元数据（含 CRC16）与 Slot B 镜像都完好，boot 校验 CRC 通过后跳 B，app 启动把 btry 清 0；bootcnt 由 29 涨到 32，正好对应这几次真实上下电。

### 真断电的原始冷启日志（COM5 实录，拔电后重新上电）

```
[BOOT] f429 bootloader V1 (HSI 16 MHz)
[BOOT] cfg copy=B seq=140 slot=1 len=167992 hash=0x3e610265 btry=0
[BOOT] btry -> 1, jump slot B

============================================
shell mode
[sn] 0048003C31335101
[shell] USART3_SHELL 115200 8N1 ready
```

上电后 `bootcnt` 由 32 变 33、`btry` 回到 0，`cfg state` = `ok seq=142 copy=B boot=33`。
抓取方法：`python out\tmp\powerup_capture.py` 开着串口监听，再物理断电重上电即可
（脚本每行带相对时间戳，掉电到上电的间隔一眼可见）。

## 还没做的（别当成已完成）

- A/B 搬运：双基址布局下不成立（见上），自愈改由恢复模式承担（已做完）。
- 升级通道只有 UART：SD 卡/USB 固件包导入、断点续传都没做。
