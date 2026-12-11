/* 板级预留节点清单：bsl_dts.h
 *
 * 目的：DTB 里有一批「声明了但按拍板不启用」的顶层设备节点（status = "disabled"，
 * 内容见 project/dts/fire_board.dtsi 的注释）。它们没有驱动，容易被当成"漏做"，
 * 也容易在换板/改配置时静默漂移。本模块在 bsl 外设初始化末尾把它们读一遍：
 *   - 节点在且 status="disabled" → INFO 打一行「reserved: <label> (<reason>)」；
 *   - 节点在但 status 不是 disabled → WARN，说明有人改了 DTS 却没改驱动；
 *   - 节点不在 → 静默（换板删掉节点是合法操作）。
 *
 * 本层只读 DTB，不碰任何寄存器，不占 VFS 节点表。
 */

#ifndef BSL_DTS_H
#define BSL_DTS_H

#include <stdint.h>

/* 扫描板级预留节点。返回扫到的节点数。可重复调用。 */
unsigned bsl_dts_reserved_check(void);

#endif /* BSL_DTS_H */

