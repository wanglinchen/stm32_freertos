#ifndef FML_CLASS_H
#define FML_CLASS_H

/* 设备分类：与 bsl/bsl_driver_list.xlsx 的分类页一一对应。
 *
 * 为什么要这张枚举，而不是按路径前缀猜：
 *   1. 分类是设备的属性，不是字符串规律。`/dev/uart/shell` 归通信、`/dev/log`
 *      归框架，路径首段分不出来；
 *   2. 新器件接入只要在节点描述符里写一个枚举值，不需要再维护第二张映射表；
 *   3. 分类就是节点描述符里的一个字段，按类枚举 = 遍历节点表比较该字段。
 *      不另设"分类服务"API：那种便利函数一旦没有跨文件调用者，就会被
 *      `-Os` 内联、被 `--gc-sections` 丢掉，check 判为假 API。
 *
 * 分类与目录的对应（fml/src 下同名子目录放该类实现）：
 *   core   框架自身：vfs/shell/log/panic/version/at
 *   hmi    人机交互：led/key/beep/tpad
 *   comm   通信：uart/can/rs485/eth
 *   storage 存储：eeprom/nor/sd
 *   sensor 传感：imu/mag/light
 *   display 显示：lcd/oled
 *   audio  音频：codec
 *
 * 怎么用：枚举设备就是遍历 `fml_vfs_at(i)` 并比较 `node->cls`——
 * 节点描述符自己带分类，不需要再查第二张表。`/dev/class` 是这个遍历的
 * 一个只读消费者，输出各类节点数。
 */

typedef enum {
    FML_CLASS_CORE = 0,
    FML_CLASS_HMI,
    FML_CLASS_COMM,
    FML_CLASS_STORAGE,
    FML_CLASS_SENSOR,
    FML_CLASS_DISPLAY,
    FML_CLASS_AUDIO,
    FML_CLASS_COUNT
} fml_class_t;

#endif
