/**
 * @file referee.c
 * @brief 拆帧、校验、数据存储与发送
 *
 * @details 拆帧：字节逐个进 rx_buf（第一个字节必须是 SOF），够帧头就验 CRC8，够整帧就验 CRC16。
 *          任一步失败只丢掉第一个字节，再从缓冲里的下一个 SOF 重新对齐，所以帧中间混进的半帧、
 *          误判的 SOF 都不会让后面的好帧丢掉。
 */

#include "referee/referee.h"

#include <string.h>

#include "referee/referee_crc.h"
#include "referee_internal.h"

#if REFEREE_RX_RING_SIZE > 0 && (REFEREE_RX_RING_SIZE & (REFEREE_RX_RING_SIZE - 1U)) != 0
#error "REFEREE_RX_RING_SIZE 必须是 2 的幂（或 0）"
#endif

REFEREE_STATIC_ASSERT(REFEREE_RX_CMD_COUNT <= 32U, "received_mask / new_mask 是 32 位");
REFEREE_STATIC_ASSERT(REFEREE_TX_DATA_MAX >= REFEREE_INTERACTION_DATA_MAX, "发送缓冲至少要放下一包 0x0301");
REFEREE_STATIC_ASSERT(REFEREE_RX_DATA_MAX <= 0xFFFFU - REFEREE_FRAME_OVERHEAD, "rx_fill 是 16 位");

/* ==================== 环形缓冲的内存序 ==================== */

#if defined(__GNUC__) || defined(__clang__)
#define RING_LOAD_ACQUIRE(p)     __atomic_load_n((p), __ATOMIC_ACQUIRE)
#define RING_STORE_RELEASE(p, v) __atomic_store_n((p), (v), __ATOMIC_RELEASE)
#else
#define RING_LOAD_ACQUIRE(p)     (*(p))
#define RING_STORE_RELEASE(p, v) (*(p) = (v))
#endif

/* ==================== */
/* ==================== 命令码 → 存储位置 ==================== */

typedef struct
{
  uint16_t cmd_id;
  uint16_t offset;   /**< 在 referee_data_t 里的偏移 */
  uint16_t size;     /**< 存储大小（= 协议长度；变长命令为上限） */
  bool     variable; /**< 变长：长度 ≤ size 都算正常 */
} cmd_entry_t;

#define ENTRY(cmd, field, var)                                                                            \
  {(uint16_t)(cmd), (uint16_t)offsetof(referee_data_t, field), (uint16_t)sizeof(((referee_data_t *)0)->field), \
   (var)}

static const cmd_entry_t k_cmds[] = {
  ENTRY(REFEREE_CMD_GAME_STATUS, game_status, false),
  ENTRY(REFEREE_CMD_GAME_RESULT, game_result, false),
  ENTRY(REFEREE_CMD_GAME_ROBOT_HP, game_robot_hp, false),
  ENTRY(REFEREE_CMD_EVENT_DATA, event_data, false),
  ENTRY(REFEREE_CMD_REFEREE_WARNING, referee_warning, false),
  ENTRY(REFEREE_CMD_DART_INFO, dart_info, false),
  ENTRY(REFEREE_CMD_ROBOT_STATUS, robot_status, false),
  ENTRY(REFEREE_CMD_POWER_HEAT_DATA, power_heat_data, false),
  ENTRY(REFEREE_CMD_ROBOT_POS, robot_pos, false),
  ENTRY(REFEREE_CMD_BUFF, buff, false),
  ENTRY(REFEREE_CMD_HURT_DATA, hurt_data, false),
  ENTRY(REFEREE_CMD_SHOOT_DATA, shoot_data, false),
  ENTRY(REFEREE_CMD_PROJECTILE_ALLOWANCE, projectile_allowance, false),
  ENTRY(REFEREE_CMD_RFID_STATUS, rfid_status, false),
  ENTRY(REFEREE_CMD_DART_CLIENT_CMD, dart_client_cmd, false),
  ENTRY(REFEREE_CMD_GROUND_ROBOT_POS, ground_robot_pos, false),
  ENTRY(REFEREE_CMD_RADAR_MARK_DATA, radar_mark_data, false),
  ENTRY(REFEREE_CMD_SENTRY_INFO, sentry_info, false),
  ENTRY(REFEREE_CMD_RADAR_INFO, radar_info, false),
  ENTRY(REFEREE_CMD_ROBOT_INTERACTION, robot_interaction, true),
  ENTRY(REFEREE_CMD_MAP_COMMAND, map_command, false),
  ENTRY(REFEREE_CMD_CUSTOM_DATA_FROM_CLIENT, custom_from_client, true),
  ENTRY(REFEREE_CMD_RADAR_ENEMY_POS, radar_enemy_pos, false),
  ENTRY(REFEREE_CMD_RADAR_ENEMY_HP, radar_enemy_hp, false),
  ENTRY(REFEREE_CMD_RADAR_ENEMY_ALLOWANCE, radar_enemy_allowance, false),
  ENTRY(REFEREE_CMD_RADAR_ENEMY_MACRO, radar_enemy_macro, false),
  ENTRY(REFEREE_CMD_RADAR_ENEMY_BUFF, radar_enemy_buff, false),
  ENTRY(REFEREE_CMD_RADAR_ENEMY_KEY, radar_enemy_key, false),
};

REFEREE_STATIC_ASSERT(sizeof(k_cmds) / sizeof(k_cmds[0]) == REFEREE_RX_CMD_COUNT, "REFEREE_RX_CMD_COUNT 与存储表不一致");

/** @return 存储表下标；不在表里返回 -1 */
static int find_slot(uint16_t cmd_id)
{
  for (unsigned i = 0; i < REFEREE_RX_CMD_COUNT; ++i)
  {
    if (k_cmds[i].cmd_id == cmd_id)
    {
      return (int)i;
    }
  }
  return -1;
}

static void lock(const referee_t *ref)
{
  if (ref->cfg.lock != NULL)
  {
    ref->cfg.lock(ref->cfg.user);
  }
}

static void unlock(const referee_t *ref)
{
  if (ref->cfg.unlock != NULL)
  {
    ref->cfg.unlock(ref->cfg.user);
  }
}

/* ==================== */
/* ==================== 初始化 ==================== */

void referee_init(referee_t *ref, const referee_config_t *cfg)
{
  if (ref == NULL)
  {
    return;
  }
  memset(ref, 0, sizeof(*ref));
  if (cfg != NULL)
  {
    ref->cfg = *cfg;
  }
  if ((ref->cfg.lock == NULL) != (ref->cfg.unlock == NULL))
  {
    // 只给了一半：宁可不锁也不能只锁不解
    ref->cfg.lock   = NULL;
    ref->cfg.unlock = NULL;
  }
  if (ref->cfg.offline_ms == 0U)
  {
    ref->cfg.offline_ms = REFEREE_DEFAULT_OFFLINE_MS;
  }
}

/* ==================== */
/* ==================== 拆帧 ==================== */

/** @brief 丢掉前 n 个字节，再丢到下一个 SOF 为止 */
static void drop_front(referee_t *ref, uint16_t n)
{
  uint16_t start = n;
  while (start < ref->rx_fill && ref->rx_buf[start] != REFEREE_SOF)
  {
    ++start;
  }
  ref->rx_fill = (uint16_t)(ref->rx_fill - start);
  if (ref->rx_fill > 0U)
  {
    memmove(ref->rx_buf, ref->rx_buf + start, ref->rx_fill);
  }
}

/** @param body 命令码 + 数据段 */
static void handle_frame(referee_t *ref, const uint8_t *body, uint16_t len, uint32_t now_ms)
{
  const uint16_t cmd_id = referee_get_u16(body);
  const uint8_t *data   = body + REFEREE_CMD_LEN;

  ref->stats.frames++;
  ref->last_frame_ms = now_ms;
  ref->has_frame     = true;

  const int slot = find_slot(cmd_id);
  if (slot >= 0)
  {
    const cmd_entry_t *e   = &k_cmds[slot];
    const uint16_t     n   = (len < e->size) ? len : e->size;
    const uint32_t     bit = (uint32_t)1U << (unsigned)slot;
    if (e->variable ? (len > e->size) : (len != e->size))
    {
      ref->stats.size_mismatch++;
    }

    uint8_t *dst = (uint8_t *)&ref->data + e->offset;
    lock(ref);
    memcpy(dst, data, n);
    memset(dst + n, 0, (size_t)(e->size - n));
    ref->last_rx_ms[slot] = now_ms;
    ref->rx_len[slot]     = n;
    ref->received_mask |= bit;
    ref->new_mask |= bit;
    unlock(ref);
  }
  else
  {
    ref->stats.unknown_cmds++;
  }

  if (ref->cfg.on_frame != NULL)
  {
    ref->cfg.on_frame(ref->cfg.user, cmd_id, data, len);
  }
}

/** @brief 缓冲里能处理的都处理掉，剩下的是一帧的开头（或空） */
static void process(referee_t *ref, uint32_t now_ms)
{
  for (;;)
  {
    if (ref->rx_fill == 0U)
    {
      return;
    }
    if (ref->rx_buf[0] != REFEREE_SOF)
    {
      drop_front(ref, 0U);
      continue;
    }
    if (ref->rx_fill < REFEREE_HEADER_LEN)
    {
      return;
    }
    if (!referee_crc8_verify(ref->rx_buf, REFEREE_HEADER_LEN))
    {
      ref->stats.crc8_errors++;
      drop_front(ref, 1U);
      continue;
    }
    const uint16_t len = referee_get_u16(ref->rx_buf + 1);
    if (len > REFEREE_RX_DATA_MAX)
    {
      ref->stats.length_errors++;
      drop_front(ref, 1U);
      continue;
    }
    const uint16_t total = (uint16_t)(len + REFEREE_FRAME_OVERHEAD);
    if (ref->rx_fill < total)
    {
      return;
    }
    if (!referee_crc16_verify(ref->rx_buf, total))
    {
      ref->stats.crc16_errors++;
      drop_front(ref, 1U);
      continue;
    }
    handle_frame(ref, ref->rx_buf + REFEREE_HEADER_LEN, len, now_ms);
    drop_front(ref, total);
  }
}

void referee_parse(referee_t *ref, const uint8_t *data, size_t len, uint32_t now_ms)
{
  if (ref == NULL || data == NULL)
  {
    return;
  }
  ref->stats.rx_bytes += (uint32_t)len;
  for (size_t i = 0; i < len; ++i)
  {
    const uint8_t b = data[i];
    if (ref->rx_fill == 0U && b != REFEREE_SOF)
    {
      continue; // 帧外的字节直接跳过
    }
    if (ref->rx_fill >= sizeof(ref->rx_buf))
    {
      drop_front(ref, 1U); // 不会发生（满之前一定已经处理掉了），防御
      if (ref->rx_fill == 0U && b != REFEREE_SOF)
      {
        continue;
      }
    }
    ref->rx_buf[ref->rx_fill++] = b;
    process(ref, now_ms);
  }
}

void referee_rx_push(referee_t *ref, const uint8_t *data, size_t len)
{
  if (ref == NULL || data == NULL)
  {
    return;
  }
#if REFEREE_RX_RING_SIZE > 0
  const uint32_t head  = ref->ring_head; // 只有本函数写，不用原子读
  const uint32_t tail  = RING_LOAD_ACQUIRE(&ref->ring_tail);
  const uint32_t space = REFEREE_RX_RING_SIZE - (head - tail);
  const uint32_t n     = (len < space) ? (uint32_t)len : space;
  for (uint32_t i = 0; i < n; ++i)
  {
    ref->ring[(head + i) & (REFEREE_RX_RING_SIZE - 1U)] = data[i];
  }
  RING_STORE_RELEASE(&ref->ring_head, head + n);
  ref->stats.ring_overflows += (uint32_t)(len - n);
#else
  ref->stats.ring_overflows += (uint32_t)len;
#endif
}

void referee_update(referee_t *ref, uint32_t now_ms)
{
  if (ref == NULL)
  {
    return;
  }
#if REFEREE_RX_RING_SIZE > 0
  uint32_t       tail = ref->ring_tail; // 只有本函数写
  const uint32_t head = RING_LOAD_ACQUIRE(&ref->ring_head);
  while (tail != head)
  {
    const uint32_t idx   = tail & (REFEREE_RX_RING_SIZE - 1U);
    const uint32_t avail = head - tail;
    const uint32_t chunk = (avail < REFEREE_RX_RING_SIZE - idx) ? avail : (REFEREE_RX_RING_SIZE - idx);
    referee_parse(ref, &ref->ring[idx], chunk, now_ms);
    tail += chunk;
    RING_STORE_RELEASE(&ref->ring_tail, tail);
  }
#else
  (void)now_ms;
#endif
}

/* ==================== */
/* ==================== 查询 ==================== */

bool referee_is_online(const referee_t *ref, uint32_t now_ms)
{
  return ref != NULL && ref->has_frame && (uint32_t)(now_ms - ref->last_frame_ms) <= ref->cfg.offline_ms;
}

bool referee_cmd_received(const referee_t *ref, uint16_t cmd_id)
{
  const int slot = find_slot(cmd_id);
  return ref != NULL && slot >= 0 && (ref->received_mask & ((uint32_t)1U << (unsigned)slot)) != 0U;
}

uint32_t referee_cmd_age_ms(const referee_t *ref, uint16_t cmd_id, uint32_t now_ms)
{
  if (!referee_cmd_received(ref, cmd_id))
  {
    return UINT32_MAX;
  }
  return (uint32_t)(now_ms - ref->last_rx_ms[find_slot(cmd_id)]);
}

uint16_t referee_cmd_len(const referee_t *ref, uint16_t cmd_id)
{
  if (!referee_cmd_received(ref, cmd_id))
  {
    return 0U;
  }
  return ref->rx_len[find_slot(cmd_id)];
}

bool referee_has_new(const referee_t *ref, uint16_t cmd_id)
{
  const int slot = find_slot(cmd_id);
  return ref != NULL && slot >= 0 && (ref->new_mask & ((uint32_t)1U << (unsigned)slot)) != 0U;
}

size_t referee_read(referee_t *ref, uint16_t cmd_id, void *dst, size_t size)
{
  const int slot = find_slot(cmd_id);
  if (ref == NULL || dst == NULL || slot < 0)
  {
    return 0U;
  }
  const cmd_entry_t *e   = &k_cmds[slot];
  const uint32_t     bit = (uint32_t)1U << (unsigned)slot;
  const size_t       n   = (size < e->size) ? size : e->size;
  size_t             valid;

  lock(ref);
  if ((ref->received_mask & bit) == 0U)
  {
    unlock(ref);
    return 0U;
  }
  memcpy(dst, (const uint8_t *)&ref->data + e->offset, n);
  valid = (n < ref->rx_len[slot]) ? n : ref->rx_len[slot];
  ref->new_mask &= ~bit;
  unlock(ref);
  return valid;
}

const referee_data_t *referee_data(const referee_t *ref)
{
  return (ref != NULL) ? &ref->data : NULL;
}

const referee_stats_t *referee_stats(const referee_t *ref)
{
  return (ref != NULL) ? &ref->stats : NULL;
}

uint8_t referee_robot_id(const referee_t *ref)
{
  return referee_cmd_received(ref, REFEREE_CMD_ROBOT_STATUS) ? ref->data.robot_status.robot_id : 0U;
}

uint16_t referee_client_id_of(uint8_t robot_id)
{
  // 有选手端的：重装 1、步兵 3/4/5、空中 6（2 为保留位）
  const uint8_t n = (robot_id > 100U) ? (uint8_t)(robot_id - 100U) : robot_id;
  if (n != 1U && (n < 3U || n > 6U))
  {
    return 0U;
  }
  if (referee_id_is_red(robot_id))
  {
    return (uint16_t)(0x0100U + n);
  }
  if (referee_id_is_blue(robot_id))
  {
    return (uint16_t)(0x0164U + n);
  }
  return 0U;
}

/* ==================== */
/* ==================== 发送 ==================== */

size_t referee_pack(uint8_t *out, size_t cap, uint16_t cmd_id, const void *data, uint16_t len, uint8_t seq)
{
  const size_t total = (size_t)len + REFEREE_FRAME_OVERHEAD;
  if (out == NULL || (len > 0U && data == NULL) || cap < total)
  {
    return 0U;
  }
  out[0] = REFEREE_SOF;
  referee_put_u16(out + 1, len);
  out[3] = seq;
  referee_crc8_append(out, REFEREE_HEADER_LEN);
  referee_put_u16(out + REFEREE_HEADER_LEN, cmd_id);
  if (len > 0U)
  {
    memmove(out + REFEREE_HEADER_LEN + REFEREE_CMD_LEN, data, len); // data 可能就在 out 里
  }
  referee_crc16_append(out, total);
  return total;
}

/** @brief 拼帧并写出；data 可以指向 tx_buf 里的数据段位置 */
static referee_status_t send_frame(referee_t *ref, uint16_t cmd_id, const void *data, uint16_t len)
{
  if (ref->cfg.write == NULL)
  {
    return REFEREE_ERR_NO_WRITER;
  }
  if (len > REFEREE_TX_DATA_MAX)
  {
    return REFEREE_ERR_TOO_LONG;
  }
  const size_t n = referee_pack(ref->tx_buf, sizeof(ref->tx_buf), cmd_id, data, len, ref->tx_seq);
  if (n == 0U)
  {
    return REFEREE_ERR_ARG;
  }
  ref->tx_seq++;
  if (!ref->cfg.write(ref->cfg.user, ref->tx_buf, n))
  {
    ref->stats.tx_errors++;
    return REFEREE_ERR_IO;
  }
  ref->stats.tx_frames++;
  return REFEREE_OK;
}

referee_status_t referee_send(referee_t *ref, uint16_t cmd_id, const void *data, uint16_t len)
{
  if (ref == NULL || (len > 0U && data == NULL))
  {
    return REFEREE_ERR_ARG;
  }
  return send_frame(ref, cmd_id, data, len);
}

referee_status_t referee_interaction_commit(referee_t *ref, uint16_t sub_cmd_id, uint16_t receiver_id, uint16_t len)
{
  if (len > REFEREE_INTERACTION_USER_MAX)
  {
    return REFEREE_ERR_TOO_LONG;
  }
  if (ref->cfg.write == NULL)
  {
    return REFEREE_ERR_NO_WRITER;
  }
  const uint8_t self = referee_robot_id(ref);
  if (self == 0U)
  {
    return REFEREE_ERR_NOT_READY;
  }
  uint8_t *body = ref->tx_buf + REFEREE_HEADER_LEN + REFEREE_CMD_LEN;
  referee_put_u16(body + 0, sub_cmd_id);
  referee_put_u16(body + 2, self);
  referee_put_u16(body + 4, receiver_id);
  return send_frame(ref, REFEREE_CMD_ROBOT_INTERACTION, body, (uint16_t)(REFEREE_INTERACTION_HEADER_LEN + len));
}

referee_status_t referee_send_interaction(referee_t *ref, uint16_t sub_cmd_id, uint16_t receiver_id,
                                          const void *data, uint16_t len)
{
  if (ref == NULL || (len > 0U && data == NULL))
  {
    return REFEREE_ERR_ARG;
  }
  if (len > REFEREE_INTERACTION_USER_MAX)
  {
    return REFEREE_ERR_TOO_LONG;
  }
  if (len > 0U)
  {
    memmove(referee_interaction_payload(ref), data, len);
  }
  return referee_interaction_commit(ref, sub_cmd_id, receiver_id, len);
}

referee_status_t referee_send_sentry_cmd(referee_t *ref, uint32_t sentry_cmd)
{
  if (ref == NULL)
  {
    return REFEREE_ERR_ARG;
  }
  referee_put_u32(referee_interaction_payload(ref), sentry_cmd);
  return referee_interaction_commit(ref, REFEREE_SUB_SENTRY_CMD, REFEREE_ID_SERVER,
                                    (uint16_t)sizeof(referee_sentry_cmd_t));
}

referee_status_t referee_send_radar_cmd(referee_t *ref, const referee_radar_cmd_t *cmd)
{
  if (ref == NULL || cmd == NULL)
  {
    return REFEREE_ERR_ARG;
  }
  memcpy(referee_interaction_payload(ref), cmd, sizeof(*cmd));
  return referee_interaction_commit(ref, REFEREE_SUB_RADAR_CMD, REFEREE_ID_SERVER,
                                    (uint16_t)sizeof(referee_radar_cmd_t));
}

referee_status_t referee_send_map_path(referee_t *ref, const referee_map_data_t *path)
{
  if (ref == NULL || path == NULL)
  {
    return REFEREE_ERR_ARG;
  }
  const uint8_t self = referee_robot_id(ref);
  if (self == 0U)
  {
    return REFEREE_ERR_NOT_READY;
  }
  uint8_t *body = ref->tx_buf + REFEREE_HEADER_LEN + REFEREE_CMD_LEN;
  memcpy(body, path, sizeof(*path));
  referee_put_u16(body + offsetof(referee_map_data_t, sender_id), self);
  return send_frame(ref, REFEREE_CMD_MAP_PATH, body, (uint16_t)sizeof(referee_map_data_t));
}

referee_status_t referee_send_custom_info(referee_t *ref, uint16_t receiver_id, const uint16_t *utf16, size_t count)
{
  enum { kMaxChars = sizeof(((referee_custom_info_t *)0)->user_data) / 2U };
  if (ref == NULL || (count > 0U && utf16 == NULL))
  {
    return REFEREE_ERR_ARG;
  }
  if (count > kMaxChars)
  {
    return REFEREE_ERR_TOO_LONG;
  }
  const uint8_t self = referee_robot_id(ref);
  if (self == 0U)
  {
    return REFEREE_ERR_NOT_READY;
  }
  uint8_t *body = ref->tx_buf + REFEREE_HEADER_LEN + REFEREE_CMD_LEN;
  memset(body, 0, sizeof(referee_custom_info_t));
  referee_put_u16(body + 0, self);
  referee_put_u16(body + 2, receiver_id);
  for (size_t i = 0; i < count; ++i)
  {
    referee_put_u16(body + 4 + 2U * i, utf16[i]);
  }
  return send_frame(ref, REFEREE_CMD_CUSTOM_INFO, body, (uint16_t)sizeof(referee_custom_info_t));
}

/* ==================== */
