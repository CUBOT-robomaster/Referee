/**
 * @file referee_protocol.h
 * @brief RoboMaster 2027 机甲大师高校系列赛通信协议 V1.0.0（2026-10-29）第 1 章「串口协议」的数据定义
 *
 * @details
 * - 帧格式：frame_header(5) + cmd_id(2) + data(n) + frame_tail(2, CRC16 整包)，小端。
 *   frame_header = SOF(0xA5) + data_length(2) + seq(1) + CRC8(1)。
 * - 结构体与协议表格逐字节对应（packed、小端；每个都有 sizeof 静态断言）。命名按协议，加 referee_ 前缀；
 *   协议里同名的 reserved 字段改成 reserved_N。
 * - 一个字里塞了多个位段的字段（0x0101、0x020D、0x0120 等）保留成整数，用位段描述符 + REFEREE_GET / REFEREE_SET 取写：
 *       uint32_t cost = (uint32_t)REFEREE_GET(info.sentry_info, REFEREE_SENTRY_INFO_BUY_REVIVE_COST);
 *       cmd = (uint32_t)REFEREE_SET(cmd, REFEREE_SENTRY_CMD_POSTURE, REFEREE_POSTURE_MOVE);
 *   位段描述符是 “起始位, 位宽” 两个数，只能放在这两个宏里用。
 * - 0x0101 / 0x0102 / 0x0103 / 0x0104 / 0x0110 的图形配置（跨字节位段）不用结构体位段表示，
 *   在 referee_ui.h 里用移位显式编码，和编译器的位段布局无关。
 * - 第 2 章「自定义终端协议」（MQTT + Protobuf，自定义终端 ↔ 服务器）不经过机器人串口，本库不涉及。
 */

#ifndef REFEREE_PROTOCOL_H
#define REFEREE_PROTOCOL_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ==================== 编译器适配 ==================== */

#if defined(__GNUC__) || defined(__clang__) || defined(__CC_ARM)
#define REFEREE_PACKED __attribute__((packed))
#else
#error "referee: 需要支持 __attribute__((packed)) 的编译器（GCC / Clang / ARMCC）"
#endif

/* 结构体直接按内存布局对应线上字节，要求小端 */
#if defined(__BYTE_ORDER__) && defined(__ORDER_LITTLE_ENDIAN__) && (__BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__)
#error "referee: 协议结构体按小端布局，只支持小端平台"
#endif

#ifdef __cplusplus
#define REFEREE_STATIC_ASSERT(cond, msg) static_assert(cond, msg)
#else
#define REFEREE_STATIC_ASSERT(cond, msg) _Static_assert(cond, msg)
#endif

/* ==================== */
/* ==================== 帧格式（表 1-2 ~ 表 1-4） ==================== */

#define REFEREE_SOF           0xA5U
#define REFEREE_HEADER_LEN    5U  /**< SOF + data_length + seq + CRC8 */
#define REFEREE_CMD_LEN       2U
#define REFEREE_TAIL_LEN      2U  /**< CRC16 */
#define REFEREE_FRAME_OVERHEAD (REFEREE_HEADER_LEN + REFEREE_CMD_LEN + REFEREE_TAIL_LEN) /**< 9 */

/** @brief 串口波特率（表 1-1）：8N1，无流控 */
#define REFEREE_BAUD_POWER_MODULE 115200U /**< 电源管理模块 User 口（常规链路） */
#define REFEREE_BAUD_VIDEO_TX     921600U /**< 图传发送端（图传链路） */

typedef struct REFEREE_PACKED
{
  uint8_t  sof;         /**< 固定 0xA5 */
  uint16_t data_length; /**< data 段长度 */
  uint8_t  seq;         /**< 包序号 */
  uint8_t  crc8;        /**< 帧头 CRC8 */
} referee_frame_header_t;

/* ==================== */
/* ==================== 命令码（表 1-5） ==================== */

typedef enum
{
  /* 常规链路：服务器 / 主控模块 → 机器人 */
  REFEREE_CMD_GAME_STATUS          = 0x0001, /**< 比赛状态，1 Hz */
  REFEREE_CMD_GAME_RESULT          = 0x0002, /**< 比赛结果，结束时触发 */
  REFEREE_CMD_GAME_ROBOT_HP        = 0x0003, /**< 机器人血量，3 Hz */
  REFEREE_CMD_EVENT_DATA           = 0x0101, /**< 场地事件，1 Hz */
  REFEREE_CMD_REFEREE_WARNING      = 0x0104, /**< 裁判警告，判罚时触发，其余 1 Hz */
  REFEREE_CMD_DART_INFO            = 0x0105, /**< 飞镖发射相关，1 Hz */
  REFEREE_CMD_ROBOT_STATUS         = 0x0201, /**< 机器人性能体系，10 Hz */
  REFEREE_CMD_POWER_HEAT_DATA      = 0x0202, /**< 缓冲能量与射击热量，10 Hz */
  REFEREE_CMD_ROBOT_POS            = 0x0203, /**< 机器人位置，1 Hz */
  REFEREE_CMD_BUFF                 = 0x0204, /**< 机器人增益，3 Hz */
  REFEREE_CMD_HURT_DATA            = 0x0206, /**< 伤害状态，伤害发生后 */
  REFEREE_CMD_SHOOT_DATA           = 0x0207, /**< 实时射击，弹丸发射后 */
  REFEREE_CMD_PROJECTILE_ALLOWANCE = 0x0208, /**< 允许发弹量与金币，10 Hz */
  REFEREE_CMD_RFID_STATUS          = 0x0209, /**< RFID 状态，3 Hz */
  REFEREE_CMD_DART_CLIENT_CMD      = 0x020A, /**< 飞镖选手端指令，3 Hz */
  REFEREE_CMD_GROUND_ROBOT_POS     = 0x020B, /**< 地面机器人位置（→ 哨兵），1 Hz */
  REFEREE_CMD_RADAR_MARK_DATA      = 0x020C, /**< 雷达标记进度（→ 雷达），1 Hz */
  REFEREE_CMD_SENTRY_INFO          = 0x020D, /**< 哨兵自主决策信息同步，1 Hz */
  REFEREE_CMD_RADAR_INFO           = 0x020E, /**< 雷达自主决策信息同步，1 Hz */

  /* 常规链路：交互 */
  REFEREE_CMD_ROBOT_INTERACTION = 0x0301, /**< 机器人交互（含 UI、哨兵 / 雷达决策指令），上限 30 Hz，双向 */
  REFEREE_CMD_MAP_COMMAND       = 0x0303, /**< 选手端小地图下发（→ 机器人） */
  REFEREE_CMD_MAP_ROBOT_DATA    = 0x0305, /**< 小地图接收雷达数据（雷达 →），上限 5 Hz */
  REFEREE_CMD_MAP_PATH          = 0x0307, /**< 小地图接收路径（哨兵 / 半自动 →），上限 1 Hz */
  REFEREE_CMD_CUSTOM_INFO       = 0x0308, /**< 小地图接收机器人消息（机器人 →），上限 3 Hz */

  /* 图传链路 */
  REFEREE_CMD_CUSTOM_DATA_TO_CLIENT   = 0x0310, /**< 机器人 → 自定义终端，300 字节，上限 50 Hz */
  REFEREE_CMD_CUSTOM_DATA_FROM_CLIENT = 0x0311, /**< 自定义终端 → 机器人，60 字节，上限 75 Hz */

  /* 雷达无线链路（信号发射源 → 雷达），10 Hz */
  REFEREE_CMD_RADAR_ENEMY_POS       = 0x0A01,
  REFEREE_CMD_RADAR_ENEMY_HP        = 0x0A02,
  REFEREE_CMD_RADAR_ENEMY_ALLOWANCE = 0x0A03,
  REFEREE_CMD_RADAR_ENEMY_MACRO     = 0x0A04,
  REFEREE_CMD_RADAR_ENEMY_BUFF      = 0x0A05,
  REFEREE_CMD_RADAR_ENEMY_KEY       = 0x0A06,
} referee_cmd_id_t;

/* ==================== */
/* ==================== ID 编号（附录二） ==================== */

typedef enum
{
  REFEREE_ID_RED_HERO        = 1,
  REFEREE_ID_RED_INFANTRY_3  = 3,
  REFEREE_ID_RED_INFANTRY_4  = 4,
  REFEREE_ID_RED_INFANTRY_5  = 5,
  REFEREE_ID_RED_AERIAL      = 6,
  REFEREE_ID_RED_SENTRY      = 7,
  REFEREE_ID_RED_DART        = 8,
  REFEREE_ID_RED_RADAR       = 9,
  REFEREE_ID_RED_BASE        = 10,
  REFEREE_ID_RED_OUTPOST     = 11, /**< R 前哨 */
  REFEREE_ID_BLUE_HERO       = 101,
  REFEREE_ID_BLUE_INFANTRY_3 = 103,
  REFEREE_ID_BLUE_INFANTRY_4 = 104,
  REFEREE_ID_BLUE_INFANTRY_5 = 105,
  REFEREE_ID_BLUE_AERIAL     = 106,
  REFEREE_ID_BLUE_SENTRY     = 107,
  REFEREE_ID_BLUE_DART       = 108,
  REFEREE_ID_BLUE_RADAR      = 109,
  REFEREE_ID_BLUE_BASE       = 110,
  REFEREE_ID_BLUE_OUTPOST    = 111, /**< B 前哨 */

  /* 选手端 */
  REFEREE_CLIENT_RED_HERO        = 0x0101,
  REFEREE_CLIENT_RED_INFANTRY_3  = 0x0103,
  REFEREE_CLIENT_RED_INFANTRY_4  = 0x0104,
  REFEREE_CLIENT_RED_INFANTRY_5  = 0x0105,
  REFEREE_CLIENT_RED_AERIAL      = 0x0106,
  REFEREE_CLIENT_BLUE_HERO       = 0x0165,
  REFEREE_CLIENT_BLUE_INFANTRY_3 = 0x0167,
  REFEREE_CLIENT_BLUE_INFANTRY_4 = 0x0168,
  REFEREE_CLIENT_BLUE_INFANTRY_5 = 0x0169,
  REFEREE_CLIENT_BLUE_AERIAL     = 0x016A,

  REFEREE_ID_SERVER = 0x8080, /**< 裁判系统服务器（哨兵 / 雷达自主决策指令的接收者） */
} referee_id_t;

/* ==================== */
/* ==================== 位段工具 ==================== */

/** @brief 取 word 的 [lo, lo + width) 位 */
static inline uint64_t referee_bits_get(uint64_t word, unsigned lo, unsigned width)
{
  const uint64_t mask = (width >= 64U) ? ~(uint64_t)0 : (((uint64_t)1 << width) - 1U);
  return (word >> lo) & mask;
}

/** @brief 把 word 的 [lo, lo + width) 位改成 value（多余的高位截掉），返回新值 */
static inline uint64_t referee_bits_set(uint64_t word, unsigned lo, unsigned width, uint64_t value)
{
  const uint64_t mask = (width >= 64U) ? ~(uint64_t)0 : (((uint64_t)1 << width) - 1U);
  return (word & ~(mask << lo)) | ((value & mask) << lo);
}

/** @brief 按位段描述符取值，例：REFEREE_GET(ev.event_data, REFEREE_EVENT_SUPPLY_ACTIVE) */
#define REFEREE_GET(word, field)        referee_bits_get((uint64_t)(word), field)
/** @brief 按位段描述符写值，返回新字（uint64_t，按原字宽度强转回去） */
#define REFEREE_SET(word, field, value) referee_bits_set((uint64_t)(word), field, (uint64_t)(value))

/* ==================== */
/* ==================== 常规链路：服务器 / 主控模块 → 机器人 ==================== */

/* ---------- 0x0001 比赛状态（表 1-6） ---------- */

typedef enum
{
  REFEREE_GAME_TYPE_RMUC           = 1, /**< 超级对抗赛 */
  REFEREE_GAME_TYPE_RMUT           = 2, /**< 高校单项赛 */
  REFEREE_GAME_TYPE_ICRA           = 3, /**< 高校人工智能挑战赛 */
  REFEREE_GAME_TYPE_RMUL_3V3       = 4, /**< 高校联盟赛 3V3 */
  REFEREE_GAME_TYPE_RMUL_INFANTRY  = 5, /**< 高校联盟赛步兵对抗 */
} referee_game_type_t;

typedef enum
{
  REFEREE_PROGRESS_NOT_STARTED = 0, /**< 未开始比赛 */
  REFEREE_PROGRESS_PREPARING   = 1, /**< 准备阶段 */
  REFEREE_PROGRESS_SELF_CHECK  = 2, /**< 十五秒裁判系统自检 */
  REFEREE_PROGRESS_COUNTDOWN   = 3, /**< 五秒倒计时 */
  REFEREE_PROGRESS_RUNNING     = 4, /**< 比赛中 */
  REFEREE_PROGRESS_SETTLING    = 5, /**< 比赛结算中 */
} referee_game_progress_t;

typedef struct REFEREE_PACKED
{
  uint8_t  game_type : 4;     /**< referee_game_type_t */
  uint8_t  game_progress : 4; /**< referee_game_progress_t */
  uint16_t stage_remain_time; /**< 当前阶段剩余时间 (s) */
  uint64_t sync_time_stamp;   /**< UNIX 时间，连上裁判系统 NTP 后有效 */
} referee_game_status_t;

/* ---------- 0x0002 比赛结果（表 1-7） ---------- */

typedef struct REFEREE_PACKED
{
  uint8_t winner; /**< 0 平局，1 红方胜，2 蓝方胜 */
} referee_game_result_t;

/* ---------- 0x0003 机器人血量（表 1-8）：未上场或被罚下为 0 ---------- */

typedef struct REFEREE_PACKED
{
  uint16_t ally_1_robot_hp;
  uint16_t reserved_1;
  uint16_t ally_3_robot_hp;
  uint16_t ally_4_robot_hp;
  int16_t  damage_difference; /**< 己方全队总伤害 − 对方全队总伤害 */
  uint16_t ally_7_robot_hp;
  uint16_t outpost_r_hp;
  uint16_t ally_base_hp;
  uint16_t outpost_b_hp;
  uint16_t enemy_base_hp;
  uint16_t ally_control_degree;  /**< 己方累计控制度 */
  uint16_t enemy_control_degree; /**< 对方累计控制度 */
} referee_game_robot_hp_t;

/* ---------- 0x0101 场地事件（表 1-9） ---------- */

typedef struct REFEREE_PACKED
{
  uint32_t event_data;   /**< 位段见 REFEREE_EVENT_* */
  uint32_t event_data_2; /**< 位段见 REFEREE_EVENT2_* */
} referee_event_data_t;

/* event_data：增益点 3 位字段 0 未激活 / 1 己方 / 2 对方 / 3 双方，己方未控制对应阵地时为 4；
 * 中央高地 2 位字段 0 / 1 己方 / 2 对方，未控制时为 3；阵地控制 0 完全控制 / 1 临时控制 / 2 未控制 */
#define REFEREE_EVENT_SUPPLY_ACTIVE      0U, 1U  /**< 己方补给区激活 */
#define REFEREE_EVENT_SMALL_RUNE         1U, 2U  /**< 己方小能量机关：0 未激活 / 1 已激活 / 2 正在激活 */
#define REFEREE_EVENT_BIG_RUNE           3U, 2U  /**< 己方大能量机关：同上 */
#define REFEREE_EVENT_FORTRESS_R         5U, 3U  /**< R 堡垒增益点 */
#define REFEREE_EVENT_FORTRESS_B         8U, 3U  /**< B 堡垒增益点 */
#define REFEREE_EVENT_BASE_POINT_R       11U, 3U /**< R 基地增益点 */
#define REFEREE_EVENT_BASE_POINT_B       14U, 3U /**< B 基地增益点 */
#define REFEREE_EVENT_HIGHLAND_POINT     17U, 1U /**< 己方制高点增益点 */
#define REFEREE_EVENT_CENTRAL_HIGHLAND_R 18U, 2U /**< R 中央高地增益点 */
#define REFEREE_EVENT_CENTRAL_HIGHLAND_B 20U, 2U /**< B 中央高地增益点 */
#define REFEREE_EVENT_OUTPOST_POINT_R    22U, 3U /**< R 前哨增益点 */
#define REFEREE_EVENT_OUTPOST_POINT_B    25U, 3U /**< B 前哨增益点 */
#define REFEREE_EVENT_OUTPOST_ZONE_R     28U, 2U /**< R 前哨阵地控制状态 */
#define REFEREE_EVENT_OUTPOST_ZONE_B     30U, 2U /**< B 前哨阵地控制状态 */

#define REFEREE_EVENT2_BASE_ZONE_R       0U, 2U  /**< R 基地阵地控制状态 */
#define REFEREE_EVENT2_BASE_ZONE_B       2U, 2U  /**< B 基地阵地控制状态 */
#define REFEREE_EVENT2_DART_HIT_TIME     4U, 9U  /**< 对方飞镖最后一次击中己方前哨站 / 基地的时间 (s, 0~420) */
#define REFEREE_EVENT2_DART_HIT_TARGET   13U, 3U /**< 其目标：0 默认 / 1 R 前哨站 / 2 基地固定 / 3 基地随机固定 / 4 基地随机移动 / 5 基地末端移动 / 6 B 前哨站 */
#define REFEREE_EVENT2_RMUL_HIGHLAND_R_ACTIVE 16U, 2U /**< R 高地控制区激活（仅 RMUL） */
#define REFEREE_EVENT2_RMUL_HIGHLAND_R_CTRL   18U, 2U /**< R 高地控制区控制：0 中立 / 1 己方 / 2 对方（仅 RMUL） */
#define REFEREE_EVENT2_RMUL_HIGHLAND_B_ACTIVE 20U, 2U
#define REFEREE_EVENT2_RMUL_HIGHLAND_B_CTRL   22U, 2U
#define REFEREE_EVENT2_RMUL_CENTER_ACTIVE     24U, 2U /**< 中央控制区激活（仅 RMUL） */
#define REFEREE_EVENT2_RMUL_CENTER_CTRL       26U, 2U

/* ---------- 0x0104 裁判警告（表 1-10） ---------- */

typedef enum
{
  REFEREE_WARNING_BOTH_YELLOW = 1, /**< 双方黄牌 */
  REFEREE_WARNING_YELLOW      = 2,
  REFEREE_WARNING_RED         = 3,
  REFEREE_WARNING_FORFEIT     = 4, /**< 判负 */
} referee_warning_level_t;

typedef struct REFEREE_PACKED
{
  uint8_t level;              /**< referee_warning_level_t */
  uint8_t offending_robot_id; /**< 违规机器人 ID；判负和双方黄牌时为 0 */
  uint8_t count;              /**< 该机器人对应判罚等级的违规次数 */
} referee_warning_t;

/* ---------- 0x0105 飞镖发射（表 1-11） ---------- */

typedef struct REFEREE_PACKED
{
  uint8_t  dart_remaining_time; /**< 己方飞镖发射剩余时间 (s) */
  uint16_t dart_info;           /**< 位段见 REFEREE_DART_INFO_* */
} referee_dart_info_t;

#define REFEREE_DART_INFO_LAST_HIT_TARGET 0U, 3U /**< 最近一次己方飞镖击中的目标（编码同 REFEREE_EVENT2_DART_HIT_TARGET） */
#define REFEREE_DART_INFO_HIT_COUNT       3U, 3U /**< 对方最近被击中的目标累计被击中次数（≤ 4） */
#define REFEREE_DART_INFO_SELECTED_TARGET 6U, 3U /**< 当前选定目标：0 前哨站或未选 / 1 基地固定 / 2 基地随机固定 / 3 基地随机移动 / 4 基地末端移动 */

/* ---------- 0x0201 机器人性能体系（表 1-12） ---------- */

typedef struct REFEREE_PACKED
{
  uint8_t  robot_id;
  uint8_t  robot_level;
  uint16_t current_hp;
  uint16_t maximum_hp;
  uint16_t shooter_barrel_cooling_value; /**< 射击热量每秒冷却值 */
  uint16_t shooter_barrel_heat_limit;    /**< 射击热量上限 */
  uint16_t chassis_power_limit;          /**< 底盘功率上限 (W) */
  float    bullet_speed_limit;           /**< 射击初速度上限 (m/s) */
  uint8_t  power_management_gimbal_output : 1;  /**< 1 = gimbal 口 24 V 输出 */
  uint8_t  power_management_chassis_output : 1; /**< 1 = chassis 口 24 V 输出 */
  uint8_t  power_management_shooter_output : 1; /**< 1 = shooter 口 24 V 输出 */
  uint8_t  reserved_1 : 5;
} referee_robot_status_t;

/* ---------- 0x0202 缓冲能量与射击热量（表 1-13） ---------- */

/** @note 2027 协议起底盘电压 / 电流 / 功率三项改为保留位，裁判系统不再提供底盘实时功率 */
typedef struct REFEREE_PACKED
{
  uint16_t reserved_1;
  uint16_t reserved_2;
  float    reserved_3;
  uint16_t buffer_energy;            /**< 缓冲能量 (J) */
  uint16_t shooter_17mm_barrel_heat; /**< 17mm 发射机构射击热量 */
  uint16_t shooter_42mm_barrel_heat; /**< 42mm 发射机构射击热量 */
} referee_power_heat_data_t;

/* ---------- 0x0203 机器人位置（表 1-14） ---------- */

typedef struct REFEREE_PACKED
{
  float x;     /**< m */
  float y;     /**< m */
  float angle; /**< 测速模块朝向 (deg)，正北为 0 */
} referee_robot_pos_t;

/* ---------- 0x0204 机器人增益（表 1-15） ---------- */

typedef struct REFEREE_PACKED
{
  uint8_t  recovery_buff;      /**< 回血增益（%/s，相对血量上限） */
  uint16_t cooling_buff;       /**< 射击热量冷却增益（直接值，/s） */
  uint8_t  defence_buff;       /**< 防御增益 (%) */
  uint8_t  vulnerability_buff; /**< 负防御增益 (%)，30 表示 −30% */
  uint16_t attack_buff;        /**< 攻击增益 (%) */
} referee_buff_t;

/* ---------- 0x0206 伤害状态（表 1-16） ---------- */

typedef enum
{
  REFEREE_HURT_ARMOR_HIT         = 0, /**< 装甲模块被弹丸攻击 */
  REFEREE_HURT_ARMOR_OFFLINE     = 1, /**< 装甲模块离线 */
  REFEREE_HURT_SUPERCAP_OFFLINE  = 2, /**< 超级电容管理模块离线 */
  REFEREE_HURT_ARMOR_COLLISION   = 5, /**< 装甲模块受到撞击 */
} referee_hurt_reason_t;

/** @note 本地判定、即时发送；是否真的扣血以服务器为准 */
typedef struct REFEREE_PACKED
{
  uint8_t  armor_id : 4;            /**< 装甲 / 测速模块 ID（弹丸、撞击、离线扣血时有效，其余为 0） */
  uint8_t  hp_deduction_reason : 4; /**< referee_hurt_reason_t */
  uint16_t hit_sequence;            /**< 命中事件序号，每发命中 +1 */
  int16_t  hit_position_x;          /**< 命中位置 x (mm)，原点为检测面左下角 */
  int16_t  hit_position_y;          /**< 命中位置 y (mm) */
} referee_hurt_data_t;

/* ---------- 0x0207 实时射击（表 1-17） ---------- */

typedef struct REFEREE_PACKED
{
  uint8_t bullet_type;         /**< 1 = 17mm，2 = 42mm */
  uint8_t shooter_number;      /**< 1 = 17mm 发射机构，3 = 42mm 发射机构 */
  uint8_t launching_frequency; /**< 射速 (Hz) */
  float   initial_speed;       /**< 初速度 (m/s) */
} referee_shoot_data_t;

/* ---------- 0x0208 允许发弹量与金币（表 1-18） ---------- */

typedef struct REFEREE_PACKED
{
  uint16_t projectile_allowance_17mm;
  uint16_t projectile_allowance_42mm;
  uint16_t remaining_gold_coin;
  uint16_t projectile_allowance_fortress; /**< 堡垒增益点提供的储备允许发弹量（与是否激活无关） */
} referee_projectile_allowance_t;

/* ---------- 0x0209 RFID 状态（表 1-19）：1 = 检测到该增益点 RFID 卡（仅赛内有效） ---------- */

typedef struct REFEREE_PACKED
{
  uint32_t rfid_status;   /**< 位见 REFEREE_RFID_* */
  uint16_t rfid_status_2; /**< 位见 REFEREE_RFID2_* */
} referee_rfid_status_t;

#define REFEREE_RFID_ALLY_SUPPLY             0U, 1U  /**< 己方补给区 */
#define REFEREE_RFID_ALLY_ASSEMBLY           1U, 1U  /**< 己方装配区增益点 */
#define REFEREE_RFID_BASE_R                  2U, 1U
#define REFEREE_RFID_BASE_B                  3U, 1U
#define REFEREE_RFID_FORTRESS_R              4U, 1U
#define REFEREE_RFID_FORTRESS_B              5U, 1U
#define REFEREE_RFID_CENTRAL_HIGHLAND_R      6U, 1U
#define REFEREE_RFID_CENTRAL_HIGHLAND_B      7U, 1U
#define REFEREE_RFID_OUTPOST_R               8U, 1U
#define REFEREE_RFID_OUTPOST_B               9U, 1U
#define REFEREE_RFID_ALLY_HIGHLAND_POINT     10U, 1U /**< 己方制高点增益点 */
#define REFEREE_RFID_RMUL_HIGHLAND_R         11U, 1U /**< 仅 RMUL */
#define REFEREE_RFID_RMUL_HIGHLAND_B         12U, 1U /**< 仅 RMUL */
#define REFEREE_RFID_RMUL_CENTER             13U, 1U /**< 仅 RMUL */
#define REFEREE_RFID_ALLY_CROSS_HIGHLAND_LOW   14U, 1U /**< 己方地形跨越（中央高地下方） */
#define REFEREE_RFID_ALLY_CROSS_HIGHLAND_HIGH  15U, 1U /**< 己方地形跨越（中央高地上方） */
#define REFEREE_RFID_ENEMY_CROSS_HIGHLAND_LOW  16U, 1U
#define REFEREE_RFID_ENEMY_CROSS_HIGHLAND_HIGH 17U, 1U
#define REFEREE_RFID_ALLY_CROSS_ROAD_LOW       18U, 1U /**< 己方地形跨越（公路下方） */
#define REFEREE_RFID_ALLY_CROSS_ROAD_HIGH      19U, 1U /**< 己方地形跨越（公路上方） */
#define REFEREE_RFID_ENEMY_CROSS_ROAD_LOW      20U, 1U
#define REFEREE_RFID_ENEMY_CROSS_ROAD_HIGH     21U, 1U
#define REFEREE_RFID_ALLY_TUNNEL_ROAD_LOW      22U, 1U /**< 己方隧道（靠近己方公路一侧下方） */
#define REFEREE_RFID_ALLY_TUNNEL_ROAD_MID      23U, 1U /**< 己方隧道（靠近己方公路一侧中间） */
#define REFEREE_RFID_ALLY_TUNNEL_ROAD_HIGH     24U, 1U /**< 己方隧道（靠近己方公路一侧上方） */
#define REFEREE_RFID_ALLY_TUNNEL_CENTRAL_LOW   25U, 1U /**< 隧道（靠近中央高地、己方梯形高地较低处） */
#define REFEREE_RFID_ALLY_TUNNEL_CENTRAL_MID   26U, 1U
#define REFEREE_RFID_ALLY_TUNNEL_CENTRAL_HIGH  27U, 1U
#define REFEREE_RFID_ALLY_TUNNEL_FAR_FAR       28U, 1U /**< 隧道（远离中央高地、距己方梯形高地较远处） */
#define REFEREE_RFID_ALLY_TUNNEL_FAR_MID       29U, 1U
#define REFEREE_RFID_ALLY_TUNNEL_FAR_NEAR      30U, 1U

#define REFEREE_RFID2_ENEMY_TUNNEL_ROAD_LOW     0U, 1U /**< 对方隧道（靠近对方公路一侧下方） */
#define REFEREE_RFID2_ENEMY_TUNNEL_ROAD_MID     1U, 1U
#define REFEREE_RFID2_ENEMY_TUNNEL_ROAD_HIGH    2U, 1U
#define REFEREE_RFID2_ENEMY_TUNNEL_CENTRAL_LOW  3U, 1U /**< 隧道（靠近中央高地、对方梯形高地较低处） */
#define REFEREE_RFID2_ENEMY_TUNNEL_CENTRAL_MID  4U, 1U
#define REFEREE_RFID2_ENEMY_TUNNEL_CENTRAL_HIGH 5U, 1U
#define REFEREE_RFID2_ENEMY_TUNNEL_FAR_FAR      6U, 1U /**< 隧道（远离中央高地、距对方梯形高地较远处） */
#define REFEREE_RFID2_ENEMY_TUNNEL_FAR_MID      7U, 1U
#define REFEREE_RFID2_ENEMY_TUNNEL_FAR_NEAR     8U, 1U

/* ---------- 0x020A 飞镖选手端指令（表 1-20） ---------- */

typedef struct REFEREE_PACKED
{
  uint8_t  dart_launch_opening_status; /**< 1 关闭 / 2 正在开启或关闭 / 0 已开启 */
  uint8_t  reserved_1;
  uint16_t target_change_time;     /**< 切换击打目标时的比赛剩余时间 (s) */
  uint16_t latest_launch_cmd_time; /**< 最后一次确定发射指令时的比赛剩余时间 (s) */
} referee_dart_client_cmd_t;

/* ---------- 0x020B 地面机器人位置（表 1-21，→ 哨兵） ---------- */

/** @note 原点为红方补给站附近围挡交点，X 沿长边指向蓝方，Y 沿短边指向红方停机坪 (m) */
typedef struct REFEREE_PACKED
{
  float hero_x;
  float hero_y;
  float reserved_1;
  float reserved_2;
  float standard_3_x;
  float standard_3_y;
  float standard_4_x;
  float standard_4_y;
  float reserved_3;
  float reserved_4;
} referee_ground_robot_position_t;

/* ---------- 0x020C 雷达标记进度（表 1-22，→ 雷达） ---------- */

typedef struct REFEREE_PACKED
{
  uint16_t mark_progress; /**< 位见 REFEREE_MARK_*：对方 ≥ 100 置 1，己方特殊标识 ≥ 50 置 1 */
} referee_radar_mark_data_t;

#define REFEREE_MARK_ENEMY_HERO     0U, 1U
#define REFEREE_MARK_ENEMY_INF_3    2U, 1U
#define REFEREE_MARK_ENEMY_INF_4    3U, 1U
#define REFEREE_MARK_ENEMY_SENTRY   5U, 1U
#define REFEREE_MARK_ALLY_HERO      6U, 1U
#define REFEREE_MARK_ALLY_INF_3     8U, 1U
#define REFEREE_MARK_ALLY_INF_4     9U, 1U
#define REFEREE_MARK_ALLY_SENTRY    11U, 1U

/* ---------- 0x020D 哨兵自主决策信息同步（表 1-23） ---------- */

typedef struct REFEREE_PACKED
{
  uint32_t sentry_info;   /**< 位段见 REFEREE_SENTRY_INFO_* */
  uint16_t sentry_info_2; /**< 位段见 REFEREE_SENTRY_INFO2_* */
  uint64_t sentry_info_3; /**< 位段见 REFEREE_SENTRY_INFO3_* */
} referee_sentry_info_t;

#define REFEREE_SENTRY_INFO_EXCHANGED_ALLOWANCE  0U, 11U  /**< 除远程兑换外已成功兑换的允许发弹量 */
#define REFEREE_SENTRY_INFO_REMOTE_ALLOWANCE_CNT 11U, 4U  /**< 远程兑换允许发弹量成功次数 */
#define REFEREE_SENTRY_INFO_REMOTE_HP_CNT        15U, 4U  /**< 远程兑换血量成功次数 */
#define REFEREE_SENTRY_INFO_CAN_FREE_REVIVE      19U, 1U  /**< 当前可以确认免费复活 */
#define REFEREE_SENTRY_INFO_CAN_BUY_REVIVE       20U, 1U  /**< 当前可以兑换立即复活 */
#define REFEREE_SENTRY_INFO_BUY_REVIVE_COST      21U, 10U /**< 兑换立即复活需要的金币数 */

#define REFEREE_SENTRY_INFO2_OUT_OF_COMBAT       0U, 1U   /**< 处于脱战状态 */
#define REFEREE_SENTRY_INFO2_TEAM_17MM_REMAIN    1U, 11U  /**< 队伍 17mm 允许发弹量剩余可兑换数 */
#define REFEREE_SENTRY_INFO2_POSTURE             12U, 2U  /**< 当前姿态：1 进攻 / 2 防御 / 3 移动 */
#define REFEREE_SENTRY_INFO2_RUNE_ACTIVATABLE    14U, 1U  /**< 己方能量机关能进入正在激活状态 */
#define REFEREE_SENTRY_INFO2_POSTURE_ENHANCED    15U, 1U  /**< 当前为强化姿态 */

#define REFEREE_SENTRY_INFO3_ATTACK_REMAIN       0U, 8U   /**< 进攻姿态弱化前剩余时长 (s) */
#define REFEREE_SENTRY_INFO3_DEFENCE_REMAIN      8U, 8U   /**< 防御姿态弱化前剩余时长 (s) */
#define REFEREE_SENTRY_INFO3_MOVE_REMAIN         16U, 8U  /**< 移动姿态弱化前剩余时长 (s) */
#define REFEREE_SENTRY_INFO3_ENH_ATTACK_REMAIN   32U, 8U  /**< 强化进攻姿态剩余时长 (s) */
#define REFEREE_SENTRY_INFO3_ENH_DEFENCE_REMAIN  40U, 8U  /**< 强化防御姿态剩余时长 (s) */
#define REFEREE_SENTRY_INFO3_ENH_MOVE_REMAIN     48U, 8U  /**< 强化移动姿态剩余时长 (s) */

/* ---------- 0x020E 雷达自主决策信息同步（表 1-24） ---------- */

typedef struct REFEREE_PACKED
{
  uint8_t  radar_info;       /**< 位段见 REFEREE_RADAR_INFO_* */
  uint8_t  radar_info_2;     /**< 位段见 REFEREE_RADAR_INFO2_* */
  uint16_t fortify_center_x; /**< 当前生效的圆形加固区域圆心 x (mm) */
  uint16_t fortify_center_y; /**< 圆心 y (mm) */
  uint16_t fortify_radius;   /**< 半径 (mm) */
} referee_radar_info_t;

#define REFEREE_RADAR_INFO_DOUBLE_VULN_CHANCE 0U, 2U /**< 触发双倍易伤的机会数（≤ 2） */
#define REFEREE_RADAR_INFO_ENEMY_DOUBLE_VULN  2U, 1U /**< 对方正在被触发双倍易伤 */
#define REFEREE_RADAR_INFO_ENCRYPT_LEVEL      3U, 2U /**< 己方加密等级（1~3） */
#define REFEREE_RADAR_INFO_KEY_MODIFIABLE     5U, 1U /**< 当前可以修改密钥 */
#define REFEREE_RADAR_INFO2_FORTIFY_ACTIVE    0U, 1U /**< 存在生效中的装甲加固区域 */
#define REFEREE_RADAR_INFO2_FORTIFY_CHANCES   1U, 3U /**< 剩余装甲加固机会数 */

/* ==================== */
/* ==================== 0x0301 机器人交互（表 1-25） ==================== */

/** @brief 机器人交互整包上限 127 字节，内容数据段最多 112 字节 */
#define REFEREE_INTERACTION_HEADER_LEN   6U
#define REFEREE_INTERACTION_USER_MAX     112U
#define REFEREE_INTERACTION_DATA_MAX     (REFEREE_INTERACTION_HEADER_LEN + REFEREE_INTERACTION_USER_MAX) /**< 118 */

/** @brief 子内容 ID */
typedef enum
{
  REFEREE_SUB_LAYER_DELETE   = 0x0100, /**< 选手端删除图层，2 字节 */
  REFEREE_SUB_FIGURE_1       = 0x0101, /**< 绘制一个图形，15 字节 */
  REFEREE_SUB_FIGURE_2       = 0x0102, /**< 绘制两个图形，30 字节 */
  REFEREE_SUB_FIGURE_5       = 0x0103, /**< 绘制五个图形，75 字节 */
  REFEREE_SUB_FIGURE_7       = 0x0104, /**< 绘制七个图形，105 字节 */
  REFEREE_SUB_CHARACTER      = 0x0110, /**< 绘制字符图形，45 字节 */
  REFEREE_SUB_SENTRY_CMD     = 0x0120, /**< 哨兵自主决策指令（→ 服务器 0x8080），4 字节 */
  REFEREE_SUB_RADAR_CMD      = 0x0121, /**< 雷达自主决策指令（→ 服务器 0x8080），13 字节 */
  REFEREE_SUB_ROBOT_COMM_MIN = 0x0200, /**< 机器人之间通信 0x0200 ~ 0x02FF，≤ 112 字节 */
  REFEREE_SUB_ROBOT_COMM_MAX = 0x02FF,
} referee_sub_cmd_id_t;

typedef struct REFEREE_PACKED
{
  uint16_t data_cmd_id; /**< 子内容 ID */
  uint16_t sender_id;   /**< 必须与自身 ID 一致 */
  uint16_t receiver_id; /**< 仅限己方；发给选手端时（雷达除外）只能发给自己的选手端 */
} referee_interaction_header_t;

typedef struct REFEREE_PACKED
{
  referee_interaction_header_t header;
  uint8_t                      user_data[REFEREE_INTERACTION_USER_MAX];
} referee_robot_interaction_data_t;

/* ---------- 子内容 0x0100 删除图层（表 1-26） ---------- */

typedef enum
{
  REFEREE_LAYER_DELETE_NOP   = 0,
  REFEREE_LAYER_DELETE_LAYER = 1, /**< 删除指定图层 */
  REFEREE_LAYER_DELETE_ALL   = 2, /**< 删除所有 */
} referee_layer_delete_type_t;

typedef struct REFEREE_PACKED
{
  uint8_t delete_type; /**< referee_layer_delete_type_t */
  uint8_t layer;       /**< 0~9 */
} referee_interaction_layer_delete_t;

/* ---------- 子内容 0x0101 ~ 0x0104 / 0x0110 图形（表 1-27 ~ 表 1-32） ---------- */

#define REFEREE_FIGURE_LEN    15U /**< 一个图形配置的线上长度 */
#define REFEREE_CHARACTER_MAX 30U /**< 0x0110 字符段长度 */

typedef enum
{
  REFEREE_FIGURE_OP_NOP    = 0,
  REFEREE_FIGURE_OP_ADD    = 1,
  REFEREE_FIGURE_OP_MODIFY = 2,
  REFEREE_FIGURE_OP_DELETE = 3,
} referee_figure_op_t;

typedef enum
{
  REFEREE_FIGURE_LINE    = 0, /**< 直线 */
  REFEREE_FIGURE_RECT    = 1, /**< 矩形 */
  REFEREE_FIGURE_CIRCLE  = 2, /**< 正圆 */
  REFEREE_FIGURE_ELLIPSE = 3, /**< 椭圆 */
  REFEREE_FIGURE_ARC     = 4, /**< 圆弧 */
  REFEREE_FIGURE_FLOAT   = 5, /**< 浮点数（显示值 = 整数 / 1000） */
  REFEREE_FIGURE_INT     = 6, /**< 整型数 */
  REFEREE_FIGURE_CHAR    = 7, /**< 字符 */
} referee_figure_type_t;

typedef enum
{
  REFEREE_COLOR_TEAM    = 0, /**< 红 / 蓝（己方颜色） */
  REFEREE_COLOR_YELLOW  = 1,
  REFEREE_COLOR_GREEN   = 2,
  REFEREE_COLOR_ORANGE  = 3,
  REFEREE_COLOR_FUCHSIA = 4, /**< 紫红色 */
  REFEREE_COLOR_PINK    = 5,
  REFEREE_COLOR_CYAN    = 6,
  REFEREE_COLOR_BLACK   = 7,
  REFEREE_COLOR_WHITE   = 8,
} referee_color_t;

/** @brief 一个图形配置的线上字节（编码见 referee_ui.h，不依赖编译器位段布局） */
typedef struct REFEREE_PACKED
{
  uint8_t bytes[REFEREE_FIGURE_LEN];
} referee_figure_wire_t;

typedef struct REFEREE_PACKED
{
  referee_figure_wire_t figure;
  uint8_t               data[REFEREE_CHARACTER_MAX];
} referee_ext_client_custom_character_t;

/* ---------- 子内容 0x0120 哨兵自主决策指令（表 1-33） ---------- */

typedef enum
{
  REFEREE_POSTURE_ATTACK       = 1,
  REFEREE_POSTURE_DEFENCE      = 2,
  REFEREE_POSTURE_MOVE         = 3, /**< 默认 */
  REFEREE_POSTURE_ENH_ATTACK   = 4, /**< 强化进攻（仅 0x0120 指令可用） */
  REFEREE_POSTURE_ENH_DEFENCE  = 5,
  REFEREE_POSTURE_ENH_MOVE     = 6,
} referee_sentry_posture_t;

typedef struct REFEREE_PACKED
{
  uint32_t sentry_cmd; /**< 位段见 REFEREE_SENTRY_CMD_* */
} referee_sentry_cmd_t;

/* 服务器按低位到高位依次处理，遇到不能处理的就忽略后面的，等下一组指令 */
#define REFEREE_SENTRY_CMD_CONFIRM_REVIVE     0U, 1U  /**< 1 = 确认复活（读条完成即复活） */
#define REFEREE_SENTRY_CMD_BUY_REVIVE         1U, 1U  /**< 1 = 确认兑换立即复活 */
#define REFEREE_SENTRY_CMD_EXCHANGE_ALLOWANCE 2U, 11U /**< 将要兑换的发弹量（累计值，必须单调递增） */
#define REFEREE_SENTRY_CMD_REMOTE_ALLOWANCE   13U, 4U /**< 远程兑换发弹量请求次数（每次只能 +1） */
#define REFEREE_SENTRY_CMD_REMOTE_HP          17U, 4U /**< 远程兑换血量请求次数（每次只能 +1） */
#define REFEREE_SENTRY_CMD_POSTURE            21U, 3U /**< referee_sentry_posture_t，默认 3 */
#define REFEREE_SENTRY_CMD_ACTIVATE_RUNE      24U, 1U /**< 1 = 确认使能量机关进入正在激活状态 */

/* ---------- 子内容 0x0121 雷达自主决策指令（表 1-34） ---------- */

typedef struct REFEREE_PACKED
{
  uint8_t  radar_cmd;         /**< 触发双倍易伤请求次数（每次只能 +1） */
  uint8_t  password_cmd;      /**< 1 = 更新己方密钥，2 = 提交破解的对方密钥 */
  uint8_t  password[6];       /**< ASCII 字母或数字 */
  uint8_t  armor_fortify_cmd; /**< 使用装甲加固请求次数（每次只能 +1） */
  uint16_t fortify_center_x;  /**< mm */
  uint16_t fortify_center_y;  /**< mm */
} referee_radar_cmd_t;

/* ==================== */
/* ==================== 小地图（1.3） ==================== */

/* ---------- 0x0303 选手端小地图下发（表 1-35） ---------- */

/** @note 一次触发会连发 5 次（间隔 100 ms），之后 1 Hz 重发最近一包，直到下一次触发；上层要自己去重 */
typedef struct REFEREE_PACKED
{
  float    target_position_x; /**< m；发送目标机器人 ID 时为 0 */
  float    target_position_y; /**< m */
  uint8_t  cmd_keyboard;      /**< 云台手按下的键盘按键通用键值，无按键为 0 */
  uint8_t  target_robot_id;   /**< 对方机器人 ID；发送坐标时为 0 */
  uint16_t cmd_source;        /**< 信息来源 ID */
} referee_map_command_t;

/* ---------- 0x0305 小地图接收雷达数据（表 1-36，雷达 → 选手端） ---------- */

/** @note 单位 cm；x、y 均为 0 视为未发送该机器人 */
typedef struct REFEREE_PACKED
{
  uint16_t enemy_hero_x;
  uint16_t enemy_hero_y;
  uint16_t reserved_1;
  uint16_t reserved_2;
  uint16_t enemy_infantry_3_x;
  uint16_t enemy_infantry_3_y;
  uint16_t enemy_infantry_4_x;
  uint16_t enemy_infantry_4_y;
  uint16_t reserved_3;
  uint16_t reserved_4;
  uint16_t enemy_sentry_x;
  uint16_t enemy_sentry_y;
  uint16_t ally_hero_x;
  uint16_t ally_hero_y;
  uint16_t reserved_5;
  uint16_t reserved_6;
  uint16_t ally_infantry_3_x;
  uint16_t ally_infantry_3_y;
  uint16_t ally_infantry_4_x;
  uint16_t ally_infantry_4_y;
  uint16_t reserved_7;
  uint16_t reserved_8;
  uint16_t ally_sentry_x;
  uint16_t ally_sentry_y;
} referee_map_robot_data_t;

/* ---------- 0x0307 小地图接收路径（表 1-37，哨兵 / 半自动 → 操作手选手端） ---------- */

#define REFEREE_MAP_PATH_POINTS 49U

typedef enum
{
  REFEREE_INTENTION_ATTACK = 1, /**< 到目标点攻击 */
  REFEREE_INTENTION_DEFEND = 2, /**< 到目标点防守 */
  REFEREE_INTENTION_MOVE   = 3, /**< 移动到目标点 */
} referee_map_intention_t;

/** @note 小地图左下角为原点，X 向右、Y 向上，单位 dm；增量相对上一个点 */
typedef struct REFEREE_PACKED
{
  uint8_t  intention; /**< referee_map_intention_t */
  uint16_t start_position_x;
  uint16_t start_position_y;
  int8_t   delta_x[REFEREE_MAP_PATH_POINTS];
  int8_t   delta_y[REFEREE_MAP_PATH_POINTS];
  uint16_t sender_id; /**< 必须与自身 ID 一致 */
} referee_map_data_t;

/* ---------- 0x0308 小地图接收机器人消息（表 1-38，机器人 → 己方选手端） ---------- */

typedef struct REFEREE_PACKED
{
  uint16_t sender_id;
  uint16_t receiver_id;  /**< 只能是己方选手端 */
  uint8_t  user_data[30]; /**< UTF-16（小端），最多 15 个字符 */
} referee_custom_info_t;

/* ==================== */
/* ==================== 图传链路（1.4） ==================== */

#define REFEREE_CUSTOM_DATA_TO_CLIENT_LEN   300U
#define REFEREE_CUSTOM_DATA_FROM_CLIENT_LEN 60U

/** @brief 0x0310 机器人 → 自定义终端（表 1-39），无重传 */
typedef struct REFEREE_PACKED
{
  uint8_t data[REFEREE_CUSTOM_DATA_TO_CLIENT_LEN];
} referee_robot_custom_data_2_t;

/** @brief 0x0311 自定义终端 → 机器人（表 1-40） */
typedef struct REFEREE_PACKED
{
  uint8_t data[REFEREE_CUSTOM_DATA_FROM_CLIENT_LEN];
} referee_robot_custom_data_t;

/* ==================== */
/* ==================== 雷达无线链路（1.5，信号发射源 → 雷达） ==================== */

/** @brief 0x0A01 对方机器人位置 (cm)（表 1-41） */
typedef struct REFEREE_PACKED
{
  uint16_t hero_x;
  uint16_t hero_y;
  uint16_t reserved_1;
  uint16_t reserved_2;
  uint16_t infantry_3_x;
  uint16_t infantry_3_y;
  uint16_t infantry_4_x;
  uint16_t infantry_4_y;
  uint16_t reserved_3;
  uint16_t reserved_4;
  uint16_t sentry_x;
  uint16_t sentry_y;
} referee_radar_enemy_pos_t;

/** @brief 0x0A02 对方机器人血量（表 1-42） */
typedef struct REFEREE_PACKED
{
  uint16_t hero_hp;
  uint16_t reserved_1;
  uint16_t infantry_3_hp;
  uint16_t infantry_4_hp;
  uint16_t reserved_2;
  uint16_t sentry_hp;
} referee_radar_enemy_hp_t;

/** @brief 0x0A03 对方机器人允许发弹量（含堡垒储备，表 1-43） */
typedef struct REFEREE_PACKED
{
  uint16_t hero_allowance;
  uint16_t infantry_3_allowance;
  uint16_t infantry_4_allowance;
  uint16_t reserved_1;
  uint16_t sentry_allowance;
} referee_radar_enemy_allowance_t;

/** @brief 0x0A04 对方队伍宏观状态（表 1-44） */
typedef struct REFEREE_PACKED
{
  uint16_t remaining_gold;
  uint16_t total_gold;
  uint32_t macro_status;   /**< 位段见 REFEREE_ENEMY_MACRO_* */
  uint32_t macro_status_2; /**< bit 0~21 为各地形跨越增益点是否检测到对方机器人（见协议表 1-44），其余见 REFEREE_ENEMY_MACRO2_* */
} referee_radar_enemy_macro_t;

/* 视角是对方：1 = 对方激活，2 = 己方激活，3 = 双方；对方未控制对应阵地时为 4（中央高地为 3） */
#define REFEREE_ENEMY_MACRO_SUPPLY_ACTIVE      0U, 1U
#define REFEREE_ENEMY_MACRO_FORTRESS_R         1U, 3U
#define REFEREE_ENEMY_MACRO_FORTRESS_B         4U, 3U
#define REFEREE_ENEMY_MACRO_BASE_POINT_R       7U, 3U
#define REFEREE_ENEMY_MACRO_BASE_POINT_B       10U, 3U
#define REFEREE_ENEMY_MACRO_HIGHLAND_POINT     13U, 1U
#define REFEREE_ENEMY_MACRO_CENTRAL_HIGHLAND_R 14U, 2U
#define REFEREE_ENEMY_MACRO_CENTRAL_HIGHLAND_B 16U, 2U
#define REFEREE_ENEMY_MACRO_OUTPOST_POINT_R    18U, 3U
#define REFEREE_ENEMY_MACRO_OUTPOST_POINT_B    21U, 3U
#define REFEREE_ENEMY_MACRO2_OUTPOST_ZONE_R    22U, 2U /**< 0 对方完全控制 / 1 临时控制 / 2 未控制 */
#define REFEREE_ENEMY_MACRO2_OUTPOST_ZONE_B    24U, 2U
#define REFEREE_ENEMY_MACRO2_BASE_ZONE_R       26U, 2U
#define REFEREE_ENEMY_MACRO2_BASE_ZONE_B       28U, 2U

/** @brief 0x0A05 对方各机器人增益与状态（表 1-45） */
typedef struct REFEREE_PACKED
{
  referee_buff_t hero;
  referee_buff_t reserved_1;
  referee_buff_t infantry_3;
  referee_buff_t infantry_4;
  referee_buff_t sentry;
  uint8_t        sentry_posture;   /**< referee_sentry_posture_t */
  uint8_t        hero_state;       /**< 0 存活 / 1 战亡 / 2 无敌不虚弱 / 3 无敌且虚弱 */
  uint8_t        reserved_2;
  uint8_t        infantry_3_state;
  uint8_t        infantry_4_state;
  uint8_t        sentry_state;
  uint16_t       fortify_center_x; /**< 对方自定义装甲模块圆形加固区域圆心 x (mm) */
  uint16_t       fortify_center_y;
  uint16_t       fortify_radius;   /**< 0 = 暂无加固情报 */
} referee_radar_enemy_buff_t;

/** @brief 0x0A06 对方干扰波密钥（表 1-46） */
typedef struct REFEREE_PACKED
{
  uint8_t key[6]; /**< ASCII 字母或数字 */
} referee_radar_enemy_key_t;

/* ==================== */
/* ==================== 长度静态检查（与表 1-5 的数据段长度一致） ==================== */

REFEREE_STATIC_ASSERT(sizeof(referee_frame_header_t) == REFEREE_HEADER_LEN, "frame_header");
REFEREE_STATIC_ASSERT(sizeof(referee_game_status_t) == 11, "0x0001");
REFEREE_STATIC_ASSERT(sizeof(referee_game_result_t) == 1, "0x0002");
REFEREE_STATIC_ASSERT(sizeof(referee_game_robot_hp_t) == 24, "0x0003");
REFEREE_STATIC_ASSERT(sizeof(referee_event_data_t) == 8, "0x0101");
REFEREE_STATIC_ASSERT(sizeof(referee_warning_t) == 3, "0x0104");
REFEREE_STATIC_ASSERT(sizeof(referee_dart_info_t) == 3, "0x0105");
REFEREE_STATIC_ASSERT(sizeof(referee_robot_status_t) == 17, "0x0201");
REFEREE_STATIC_ASSERT(sizeof(referee_power_heat_data_t) == 14, "0x0202");
REFEREE_STATIC_ASSERT(sizeof(referee_robot_pos_t) == 12, "0x0203");
REFEREE_STATIC_ASSERT(sizeof(referee_buff_t) == 7, "0x0204");
REFEREE_STATIC_ASSERT(sizeof(referee_hurt_data_t) == 7, "0x0206");
REFEREE_STATIC_ASSERT(sizeof(referee_shoot_data_t) == 7, "0x0207");
REFEREE_STATIC_ASSERT(sizeof(referee_projectile_allowance_t) == 8, "0x0208");
REFEREE_STATIC_ASSERT(sizeof(referee_rfid_status_t) == 6, "0x0209");
REFEREE_STATIC_ASSERT(sizeof(referee_dart_client_cmd_t) == 6, "0x020A");
REFEREE_STATIC_ASSERT(sizeof(referee_ground_robot_position_t) == 40, "0x020B");
REFEREE_STATIC_ASSERT(sizeof(referee_radar_mark_data_t) == 2, "0x020C");
REFEREE_STATIC_ASSERT(sizeof(referee_sentry_info_t) == 14, "0x020D");
REFEREE_STATIC_ASSERT(sizeof(referee_radar_info_t) == 8, "0x020E");
REFEREE_STATIC_ASSERT(sizeof(referee_robot_interaction_data_t) == 118, "0x0301");
REFEREE_STATIC_ASSERT(sizeof(referee_interaction_layer_delete_t) == 2, "0x0301/0x0100");
REFEREE_STATIC_ASSERT(sizeof(referee_ext_client_custom_character_t) == 45, "0x0301/0x0110");
REFEREE_STATIC_ASSERT(sizeof(referee_sentry_cmd_t) == 4, "0x0301/0x0120");
REFEREE_STATIC_ASSERT(sizeof(referee_radar_cmd_t) == 13, "0x0301/0x0121");
REFEREE_STATIC_ASSERT(sizeof(referee_map_command_t) == 12, "0x0303");
REFEREE_STATIC_ASSERT(sizeof(referee_map_robot_data_t) == 48, "0x0305");
REFEREE_STATIC_ASSERT(sizeof(referee_map_data_t) == 105, "0x0307");
REFEREE_STATIC_ASSERT(sizeof(referee_custom_info_t) == 34, "0x0308");
REFEREE_STATIC_ASSERT(sizeof(referee_robot_custom_data_2_t) == 300, "0x0310");
REFEREE_STATIC_ASSERT(sizeof(referee_robot_custom_data_t) == 60, "0x0311");
REFEREE_STATIC_ASSERT(sizeof(referee_radar_enemy_pos_t) == 24, "0x0A01");
REFEREE_STATIC_ASSERT(sizeof(referee_radar_enemy_hp_t) == 12, "0x0A02");
REFEREE_STATIC_ASSERT(sizeof(referee_radar_enemy_allowance_t) == 10, "0x0A03");
REFEREE_STATIC_ASSERT(sizeof(referee_radar_enemy_macro_t) == 12, "0x0A04");
REFEREE_STATIC_ASSERT(sizeof(referee_radar_enemy_buff_t) == 47, "0x0A05");
REFEREE_STATIC_ASSERT(sizeof(referee_radar_enemy_key_t) == 6, "0x0A06");

/* ==================== */

#ifdef __cplusplus
}
#endif

#endif /* REFEREE_PROTOCOL_H */
