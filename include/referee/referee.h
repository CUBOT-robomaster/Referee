/**
 * @file referee.h
 * @brief 裁判系统串口协议：拆帧、校验、数据存储与发送（纯 C，与串口驱动 / RTOS 无关）
 *
 * @details
 * 【怎么接】库不碰任何硬件，三条边界都由上层给：
 *   - 收：字节从哪来都行。
 *       · 串口驱动自己有缓冲、在任务里读字节：直接 referee_parse(ref, buf, n, now_ms)
 *       · 在中断里拿到字节：referee_rx_push(ref, buf, n)（单生产者无锁环形缓冲），
 *         任务里周期调 referee_update(ref, now_ms) 取出并解析
 *   - 发：referee_config_t::write 回调，库把拼好的整帧交给它（可以为 NULL = 只收不发）
 *   - 时间：now_ms 由调用方传（任意单调递增的毫秒计数，允许 32 位回绕）
 *
 * 【线程模型】
 *   - referee_parse / referee_update / referee_send* 由**同一个**任务调用（不可重入：共用拆帧与发送缓冲）。
 *   - referee_rx_push 可以在中断里调，但只能有一个生产者。
 *   - 别的任务读数据：用 referee_read()（拷贝在 lock / unlock 回调之间完成）；
 *     不配 lock 时 referee_read() 和 referee_data() 一样不加保护，适合单任务使用。
 *     lock / unlock 只包住几十到一百多字节的 memcpy，可以直接用关中断 / 临界区。
 *
 * 【数据存储】每个机器人能收到的命令码在 referee_data_t 里有一份“最近一次”的副本，
 *   附带接收时间、实际长度和“有新数据”标志；所有合法帧（含未知命令码）都会再经 on_frame 回调交给上层，
 *   0x0301 机器人交互、0x0303 小地图指令、0x0311 自定义控制这类事件型数据建议在回调里处理。
 *
 * 【发送频率】库不限速。协议的限制：0x0301 整体上行 ≤ 30 Hz（与子内容 ID 无关），
 *   0x0305 ≤ 5 Hz，0x0307 ≤ 1 Hz，0x0308 ≤ 3 Hz，0x0310 ≤ 50 Hz；常规链路串口 115200 baud。
 */

#ifndef REFEREE_H
#define REFEREE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "referee/referee_conf.h"
#include "referee/referee_protocol.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ==================== 类型 ==================== */

typedef enum
{
  REFEREE_OK = 0,
  REFEREE_ERR_ARG,       /**< 参数非法（空指针、子内容 ID / 长度不合协议） */
  REFEREE_ERR_TOO_LONG,  /**< 数据段超过 REFEREE_TX_DATA_MAX 或子协议上限 */
  REFEREE_ERR_NO_WRITER, /**< 没配 write 回调 */
  REFEREE_ERR_NOT_READY, /**< 需要本机 ID（还没收到 0x0201），或本机没有对应的选手端 */
  REFEREE_ERR_IO,        /**< write 回调返回失败 */
} referee_status_t;

/**
 * @brief 发送回调：把一整帧交给串口
 * @return true = 全部字节已被接受（进了驱动的发送缓冲即可）；调用返回后库会复用 data 指向的缓冲
 */
typedef bool (*referee_write_fn)(void *user, const uint8_t *data, size_t len);

/**
 * @brief 帧回调：每收到一帧 CRC 正确的帧调一次（已知命令码在存储更新之后调）
 * @param data 数据段（不含帧头、命令码、帧尾），只在回调期间有效
 */
typedef void (*referee_frame_fn)(void *user, uint16_t cmd_id, const uint8_t *data, uint16_t len);

/** @brief 锁回调（保护数据存储；可以是关中断 / 临界区，持有时间只有一次 memcpy） */
typedef void (*referee_lock_fn)(void *user);

typedef struct
{
  referee_write_fn write;      /**< 发送；NULL = 只收不发 */
  referee_frame_fn on_frame;   /**< 帧回调；可以为 NULL */
  referee_lock_fn  lock;       /**< 可以为 NULL（与 unlock 同时给或同时不给） */
  referee_lock_fn  unlock;
  void            *user;       /**< 原样传给上面四个回调 */
  uint32_t         offline_ms; /**< 离线判定时间；0 = REFEREE_DEFAULT_OFFLINE_MS */
} referee_config_t;

/** @brief 机器人能收到的各命令码的最近一次数据 */
typedef struct
{
  referee_game_status_t            game_status;          /**< 0x0001 */
  referee_game_result_t            game_result;          /**< 0x0002 */
  referee_game_robot_hp_t          game_robot_hp;        /**< 0x0003 */
  referee_event_data_t             event_data;           /**< 0x0101 */
  referee_warning_t                referee_warning;      /**< 0x0104 */
  referee_dart_info_t              dart_info;            /**< 0x0105 */
  referee_robot_status_t           robot_status;         /**< 0x0201 */
  referee_power_heat_data_t        power_heat_data;      /**< 0x0202 */
  referee_robot_pos_t              robot_pos;            /**< 0x0203 */
  referee_buff_t                   buff;                 /**< 0x0204 */
  referee_hurt_data_t              hurt_data;            /**< 0x0206 */
  referee_shoot_data_t             shoot_data;           /**< 0x0207 */
  referee_projectile_allowance_t   projectile_allowance; /**< 0x0208 */
  referee_rfid_status_t            rfid_status;          /**< 0x0209 */
  referee_dart_client_cmd_t        dart_client_cmd;      /**< 0x020A */
  referee_ground_robot_position_t  ground_robot_pos;     /**< 0x020B */
  referee_radar_mark_data_t        radar_mark_data;      /**< 0x020C */
  referee_sentry_info_t            sentry_info;          /**< 0x020D */
  referee_radar_info_t             radar_info;           /**< 0x020E */
  referee_robot_interaction_data_t robot_interaction;    /**< 0x0301（最近一包，长度见 referee_cmd_len()） */
  referee_map_command_t            map_command;          /**< 0x0303 */
  referee_robot_custom_data_t      custom_from_client;   /**< 0x0311（长度见 referee_cmd_len()） */
  referee_radar_enemy_pos_t        radar_enemy_pos;      /**< 0x0A01 */
  referee_radar_enemy_hp_t         radar_enemy_hp;       /**< 0x0A02 */
  referee_radar_enemy_allowance_t  radar_enemy_allowance;/**< 0x0A03 */
  referee_radar_enemy_macro_t      radar_enemy_macro;    /**< 0x0A04 */
  referee_radar_enemy_buff_t       radar_enemy_buff;     /**< 0x0A05 */
  referee_radar_enemy_key_t        radar_enemy_key;      /**< 0x0A06 */
} referee_data_t;

/** @brief referee_data_t 里存储的命令码个数 */
#define REFEREE_RX_CMD_COUNT 28U

typedef struct
{
  uint32_t rx_bytes;       /**< 进入拆帧的字节数 */
  uint32_t frames;         /**< CRC 正确的帧 */
  uint32_t crc8_errors;    /**< 帧头 CRC8 错 */
  uint32_t crc16_errors;   /**< 整包 CRC16 错 */
  uint32_t length_errors;  /**< data_length 超过 REFEREE_RX_DATA_MAX */
  uint32_t size_mismatch;  /**< 已知命令码但长度与协议不符（按较短的拷贝、其余清零） */
  uint32_t unknown_cmds;   /**< 不在存储表里的命令码（仍会交给 on_frame） */
  uint32_t ring_overflows; /**< referee_rx_push() 因环形缓冲满丢掉的字节 */
  uint32_t tx_frames;      /**< write 成功的帧 */
  uint32_t tx_errors;      /**< write 失败的帧 */
} referee_stats_t;

/**
 * @brief 库实例。字段公开只是为了能静态分配，**请只通过下面的函数访问**。
 * @note 大小约 1.5 KB + REFEREE_RX_RING_SIZE；不涉及 DMA，可以放在任意 RAM。
 */
typedef struct
{
  referee_config_t cfg;
  referee_data_t   data;
  referee_stats_t  stats;

  uint32_t last_rx_ms[REFEREE_RX_CMD_COUNT];
  uint16_t rx_len[REFEREE_RX_CMD_COUNT];
  uint32_t received_mask; /**< 每个命令码一位：收到过 */
  uint32_t new_mask;      /**< 每个命令码一位：收到后还没被 referee_read() 读走 */
  uint32_t last_frame_ms;
  bool     has_frame;

  uint16_t rx_fill;
  uint8_t  rx_buf[REFEREE_FRAME_OVERHEAD + REFEREE_RX_DATA_MAX];

  uint8_t tx_seq;
  uint8_t tx_buf[REFEREE_FRAME_OVERHEAD + REFEREE_TX_DATA_MAX];

#if REFEREE_RX_RING_SIZE > 0
  volatile uint32_t ring_head; /**< 生产者（referee_rx_push）写 */
  volatile uint32_t ring_tail; /**< 消费者（referee_update）写 */
  uint8_t           ring[REFEREE_RX_RING_SIZE];
#endif
} referee_t;

/* ==================== */
/* ==================== 初始化 ==================== */

/**
 * @brief 清空实例并保存配置（可重复调用；cfg 可以为 NULL = 全默认、只收不发）
 * @note 不能和 referee_rx_push() 并发（中断里的生产者要在 init 之后再开始投递）
 */
void referee_init(referee_t *ref, const referee_config_t *cfg);

/* ==================== */
/* ==================== 接收 ==================== */

/**
 * @brief 中断安全地投递收到的字节（单生产者），由 referee_update() 解析
 * @note 环形缓冲满时丢掉放不下的字节并计数；REFEREE_RX_RING_SIZE = 0 时整个丢弃
 */
void referee_rx_push(referee_t *ref, const uint8_t *data, size_t len);

/** @brief 立即拆帧并处理（任务上下文；任意切分的字节流都可以） */
void referee_parse(referee_t *ref, const uint8_t *data, size_t len, uint32_t now_ms);

/** @brief 周期更新：取出 referee_rx_push() 投递的字节并解析（不用环形缓冲时可以不调） */
void referee_update(referee_t *ref, uint32_t now_ms);

/* ==================== */
/* ==================== 查询 ==================== */

/** @brief offline_ms 内收到过合法帧 */
bool referee_is_online(const referee_t *ref, uint32_t now_ms);

/** @brief 是否收到过该命令码 */
bool referee_cmd_received(const referee_t *ref, uint16_t cmd_id);

/** @brief 该命令码距上次收到的时间 (ms)；没收到过或不在存储表里返回 UINT32_MAX */
uint32_t referee_cmd_age_ms(const referee_t *ref, uint16_t cmd_id, uint32_t now_ms);

/** @brief 该命令码上次收到的实际数据段长度；没收到过返回 0 */
uint16_t referee_cmd_len(const referee_t *ref, uint16_t cmd_id);

/** @brief 收到后还没被 referee_read() 读走 */
bool referee_has_new(const referee_t *ref, uint16_t cmd_id);

/**
 * @brief 在锁内把该命令码的最近数据拷到 dst，并清掉“有新数据”标志
 * @param size dst 的大小；一般传 sizeof(对应结构体)
 * @return 拷贝的字节数 = min(size, 存储大小)；没收到过或不在存储表里返回 0（dst 不动）
 */
size_t referee_read(referee_t *ref, uint16_t cmd_id, void *dst, size_t size);

/** @brief 直接访问数据存储（不加锁；单任务使用或能容忍撕裂读时用） */
const referee_data_t *referee_data(const referee_t *ref);

/** @brief 统计计数 */
const referee_stats_t *referee_stats(const referee_t *ref);

/** @brief 本机机器人 ID（来自 0x0201）；还没收到返回 0 */
uint8_t referee_robot_id(const referee_t *ref);

/** @brief 机器人 ID 对应的选手端 ID；没有选手端（哨兵、飞镖、雷达等）返回 0 */
uint16_t referee_client_id_of(uint8_t robot_id);

/** @brief 机器人 ID 是否属于红方（1~11）；蓝方是 101~111 */
static inline bool referee_id_is_red(uint16_t robot_id)
{
  return robot_id >= 1U && robot_id <= 11U;
}

static inline bool referee_id_is_blue(uint16_t robot_id)
{
  return robot_id >= 101U && robot_id <= 111U;
}

/* ==================== */
/* ==================== 发送 ==================== */

/**
 * @brief 把一帧拼到 out（不依赖实例，可单独使用）
 * @return 整帧长度（len + 9）；cap 不够或参数非法返回 0
 */
size_t referee_pack(uint8_t *out, size_t cap, uint16_t cmd_id, const void *data, uint16_t len, uint8_t seq);

/** @brief 拼帧（自动递增 seq）并经 write 回调发出 */
referee_status_t referee_send(referee_t *ref, uint16_t cmd_id, const void *data, uint16_t len);

/**
 * @brief 发一包 0x0301 机器人交互：自动填 data_cmd_id / sender_id（本机 ID）/ receiver_id
 * @param len 内容数据段长度（≤ 112）
 */
referee_status_t referee_send_interaction(referee_t *ref, uint16_t sub_cmd_id, uint16_t receiver_id,
                                          const void *data, uint16_t len);

/** @brief 0x0301 / 0x0120 哨兵自主决策指令（发给服务器 0x8080）；位段用 REFEREE_SENTRY_CMD_* 组装 */
referee_status_t referee_send_sentry_cmd(referee_t *ref, uint32_t sentry_cmd);

/** @brief 0x0301 / 0x0121 雷达自主决策指令（发给服务器 0x8080） */
referee_status_t referee_send_radar_cmd(referee_t *ref, const referee_radar_cmd_t *cmd);

/**
 * @brief 0x0307 小地图路径：自动填 sender_id 后发出（path 本身不改）
 */
referee_status_t referee_send_map_path(referee_t *ref, const referee_map_data_t *path);

/**
 * @brief 0x0308 选手端小地图消息：UTF-16 字符（主机字节序），最多 15 个，不足补 0
 * @param receiver_id 己方选手端 ID
 */
referee_status_t referee_send_custom_info(referee_t *ref, uint16_t receiver_id, const uint16_t *utf16,
                                          size_t count);

/* ==================== */

#ifdef __cplusplus
}
#endif

#endif /* REFEREE_H */
