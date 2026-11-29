/**
 * @file referee_conf.h
 * @brief 编译期配置（都能用 -D 覆盖；CMake 里改 target_compile_definitions(referee PUBLIC …)）
 *
 * @note 这些宏决定 referee_t 的大小，**所有包含 referee.h 的编译单元必须看到同样的值**，
 *       所以只能用 PUBLIC 编译定义覆盖，不要在某个 .c 里 #define 后再包含。
 */

#ifndef REFEREE_CONF_H
#define REFEREE_CONF_H

/**
 * @brief 接收帧的 data 段最大长度（字节）
 * @details 协议里机器人能收到的最长数据段是 0x0301 的 118 字节；
 *          默认按协议最长的 0x0310（300 字节）留，换协议版本也不用改。超过的帧按长度错误丢弃。
 */
#ifndef REFEREE_RX_DATA_MAX
#define REFEREE_RX_DATA_MAX 300U
#endif

/**
 * @brief 发送帧的 data 段最大长度（字节），决定 referee_t 里发送缓冲的大小
 * @details 默认 300 能发 0x0310（图传链路自定义数据）；只走常规链路时 118 就够。
 */
#ifndef REFEREE_TX_DATA_MAX
#define REFEREE_TX_DATA_MAX 300U
#endif

/**
 * @brief referee_rx_push() 用的接收环形缓冲大小（字节，必须是 2 的幂；0 = 不要环形缓冲）
 * @details 只有中断里直接投字节、任务里 referee_update() 解析时才需要。
 *          串口驱动自己有缓冲（例如 ICBSP 的 BspUartT 流缓冲区）时设 0，直接 referee_parse()。
 *          容量按“两次 referee_update() 之间最多收到的字节数”的 2 倍以上取：
 *          921600 baud 约 92 B/ms，115200 baud 约 11.5 B/ms。
 */
#ifndef REFEREE_RX_RING_SIZE
#define REFEREE_RX_RING_SIZE 1024U
#endif

/** @brief 默认离线判定时间（毫秒）：这么久没收到任何合法帧就认为裁判系统离线 */
#ifndef REFEREE_DEFAULT_OFFLINE_MS
#define REFEREE_DEFAULT_OFFLINE_MS 1000U
#endif

#endif /* REFEREE_CONF_H */
