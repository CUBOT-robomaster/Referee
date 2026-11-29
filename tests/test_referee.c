/**
 * @file test_referee.c
 * @brief 主机单元测试（无框架，失败时打印位置并以非 0 退出）
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "referee/referee.h"
#include "referee/referee_crc.h"
#include "referee/referee_ui.h"

static int g_failures = 0;
static int g_checks   = 0;

#define CHECK(cond)                                                       \
  do                                                                      \
  {                                                                       \
    ++g_checks;                                                           \
    if (!(cond))                                                          \
    {                                                                     \
      ++g_failures;                                                       \
      fprintf(stderr, "%s:%d: CHECK(%s) 失败\n", __FILE__, __LINE__, #cond); \
    }                                                                     \
  } while (0)

#define CHECK_EQ(a, b)                                                                                  \
  do                                                                                                    \
  {                                                                                                     \
    ++g_checks;                                                                                         \
    const long long _a = (long long)(a), _b = (long long)(b);                                           \
    if (_a != _b)                                                                                       \
    {                                                                                                   \
      ++g_failures;                                                                                     \
      fprintf(stderr, "%s:%d: CHECK_EQ(%s, %s) 失败：%lld != %lld\n", __FILE__, __LINE__, #a, #b, _a, _b); \
    }                                                                                                   \
  } while (0)

/* ==================== 测试桩 ==================== */

typedef struct
{
  uint8_t  buf[4096];
  size_t   len;
  int      frames;
  bool     fail;
  int      lock_depth;
  int      lock_calls;
  uint16_t last_cmd;
  uint16_t last_len;
  int      frame_cb_calls;
} stub_t;

static bool stub_write(void *user, const uint8_t *data, size_t len)
{
  stub_t *s = (stub_t *)user;
  if (s->fail || s->len + len > sizeof(s->buf))
  {
    return false;
  }
  memcpy(s->buf + s->len, data, len);
  s->len += len;
  s->frames++;
  return true;
}

static void stub_frame(void *user, uint16_t cmd_id, const uint8_t *data, uint16_t len)
{
  (void)data;
  stub_t *s = (stub_t *)user;
  s->last_cmd = cmd_id;
  s->last_len = len;
  s->frame_cb_calls++;
}

static void stub_lock(void *user)
{
  stub_t *s = (stub_t *)user;
  s->lock_depth++;
  s->lock_calls++;
}

static void stub_unlock(void *user)
{
  ((stub_t *)user)->lock_depth--;
}

static void make(referee_t *ref, stub_t *s)
{
  memset(s, 0, sizeof(*s));
  const referee_config_t cfg = {
    .write = stub_write, .on_frame = stub_frame, .lock = stub_lock, .unlock = stub_unlock, .user = s, .offline_ms = 500U};
  referee_init(ref, &cfg);
}

static size_t pack(uint8_t *out, uint16_t cmd, const void *data, uint16_t len)
{
  return referee_pack(out, 512U, cmd, data, len, 0x42U);
}

static referee_robot_status_t sample_status(uint8_t id)
{
  referee_robot_status_t st;
  memset(&st, 0, sizeof(st));
  st.robot_id                        = id;
  st.robot_level                     = 3;
  st.current_hp                      = 400;
  st.maximum_hp                      = 600;
  st.chassis_power_limit             = 120;
  st.bullet_speed_limit              = 25.0f;
  st.power_management_chassis_output = 1;
  return st;
}

/* ==================== */
/* ==================== CRC ==================== */

static uint8_t crc8_bitwise(const uint8_t *p, size_t n)
{
  uint8_t c = 0xFFU;
  while (n--)
  {
    c ^= *p++;
    for (int i = 0; i < 8; ++i)
    {
      c = (uint8_t)((c & 1U) ? (c >> 1) ^ 0x8CU : (c >> 1));
    }
  }
  return c;
}

static uint16_t crc16_bitwise(const uint8_t *p, size_t n)
{
  uint16_t c = 0xFFFFU;
  while (n--)
  {
    c ^= *p++;
    for (int i = 0; i < 8; ++i)
    {
      c = (uint16_t)((c & 1U) ? (c >> 1) ^ 0x8408U : (c >> 1));
    }
  }
  return c;
}

static void test_crc(void)
{
  const uint8_t check[] = "123456789";
  CHECK_EQ(referee_crc16(check, 9, REFEREE_CRC16_INIT), 0x6F91); // CRC-16/MCRF4XX 标准校验值

  uint8_t  buf[300];
  uint32_t x = 12345U;
  for (size_t n = 0; n <= sizeof(buf); n += 7)
  {
    for (size_t i = 0; i < n; ++i)
    {
      x      = x * 1103515245U + 12345U;
      buf[i] = (uint8_t)(x >> 16);
    }
    CHECK_EQ(referee_crc8(buf, n, REFEREE_CRC8_INIT), crc8_bitwise(buf, n));
    CHECK_EQ(referee_crc16(buf, n, REFEREE_CRC16_INIT), crc16_bitwise(buf, n));
  }

  uint8_t f[12] = {0xA5, 3, 0, 1};
  referee_crc8_append(f, 5);
  CHECK(referee_crc8_verify(f, 5));
  f[1] ^= 1U;
  CHECK(!referee_crc8_verify(f, 5));
  referee_crc16_append(f, sizeof(f));
  CHECK(referee_crc16_verify(f, sizeof(f)));
  f[6] ^= 0x80U;
  CHECK(!referee_crc16_verify(f, sizeof(f)));
}

/* ==================== */
/* ==================== 收 ==================== */

static void test_roundtrip(void)
{
  referee_t ref;
  stub_t    s;
  make(&ref, &s);

  uint8_t                      frame[64];
  const referee_robot_status_t st = sample_status(REFEREE_ID_BLUE_INFANTRY_3);
  const size_t                 n  = pack(frame, REFEREE_CMD_ROBOT_STATUS, &st, sizeof(st));
  CHECK_EQ(n, 17 + 9);
  CHECK_EQ(frame[0], 0xA5);
  CHECK_EQ(frame[1], 17);
  CHECK_EQ(frame[3], 0x42);
  CHECK_EQ(frame[5], 0x01);
  CHECK_EQ(frame[6], 0x02);

  CHECK(!referee_is_online(&ref, 0));
  CHECK_EQ(referee_robot_id(&ref), 0);
  CHECK_EQ(referee_cmd_age_ms(&ref, REFEREE_CMD_ROBOT_STATUS, 0), UINT32_MAX);

  referee_parse(&ref, frame, n, 1000U);
  CHECK_EQ(referee_stats(&ref)->frames, 1);
  CHECK(referee_is_online(&ref, 1500U));
  CHECK(!referee_is_online(&ref, 1501U));
  CHECK_EQ(referee_robot_id(&ref), 103);
  CHECK(referee_has_new(&ref, REFEREE_CMD_ROBOT_STATUS));
  CHECK_EQ(referee_cmd_age_ms(&ref, REFEREE_CMD_ROBOT_STATUS, 1250U), 250);
  CHECK_EQ(referee_cmd_len(&ref, REFEREE_CMD_ROBOT_STATUS), 17);
  CHECK_EQ(s.frame_cb_calls, 1);
  CHECK_EQ(s.last_cmd, REFEREE_CMD_ROBOT_STATUS);
  CHECK_EQ(s.lock_depth, 0);

  referee_robot_status_t out;
  CHECK_EQ(referee_read(&ref, REFEREE_CMD_ROBOT_STATUS, &out, sizeof(out)), 17);
  CHECK(!referee_has_new(&ref, REFEREE_CMD_ROBOT_STATUS));
  CHECK_EQ(out.chassis_power_limit, 120);
  CHECK_EQ(out.maximum_hp, 600);
  CHECK(out.bullet_speed_limit == 25.0f);
  CHECK_EQ(out.power_management_chassis_output, 1);
  CHECK_EQ(out.power_management_gimbal_output, 0);
  CHECK_EQ(referee_data(&ref)->robot_status.current_hp, 400);
  CHECK_EQ(s.lock_depth, 0);
  CHECK(s.lock_calls >= 2);

  // 没收到过的命令码
  referee_buff_t buff;
  memset(&buff, 0xEE, sizeof(buff));
  CHECK_EQ(referee_read(&ref, REFEREE_CMD_BUFF, &buff, sizeof(buff)), 0);
  CHECK_EQ(buff.attack_buff, 0xEEEE);
  CHECK(!referee_cmd_received(&ref, REFEREE_CMD_BUFF));

  // 32 位时间回绕
  referee_parse(&ref, frame, n, 0xFFFFFF00U);
  CHECK(referee_is_online(&ref, 0x00000010U));
  CHECK_EQ(referee_cmd_age_ms(&ref, REFEREE_CMD_ROBOT_STATUS, 0x00000010U), 0x110);
}

static void test_bitfield_layout(void)
{
  referee_t ref;
  stub_t    s;
  make(&ref, &s);

  // 0x0001：低 4 位比赛类型，高 4 位阶段
  const uint8_t gs[11] = {0x41, 0x2C, 0x01, 1, 2, 3, 4, 5, 6, 7, 8};
  uint8_t       frame[32];
  referee_parse(&ref, frame, pack(frame, REFEREE_CMD_GAME_STATUS, gs, sizeof(gs)), 0);
  const referee_game_status_t *g = &referee_data(&ref)->game_status;
  CHECK_EQ(g->game_type, REFEREE_GAME_TYPE_RMUC);
  CHECK_EQ(g->game_progress, REFEREE_PROGRESS_RUNNING);
  CHECK_EQ(g->stage_remain_time, 300);
  CHECK(g->sync_time_stamp == 0x0807060504030201ULL);

  // 0x0206：低 4 位装甲 ID，高 4 位原因
  const uint8_t hd[7] = {0x13, 0x05, 0x00, 0x10, 0x00, 0xFF, 0xFF};
  referee_parse(&ref, frame, pack(frame, REFEREE_CMD_HURT_DATA, hd, sizeof(hd)), 0);
  const referee_hurt_data_t *h = &referee_data(&ref)->hurt_data;
  CHECK_EQ(h->armor_id, 3);
  CHECK_EQ(h->hp_deduction_reason, REFEREE_HURT_ARMOR_OFFLINE);
  CHECK_EQ(h->hit_sequence, 5);
  CHECK_EQ(h->hit_position_x, 16);
  CHECK_EQ(h->hit_position_y, -1);

  // 0x020D 位段描述符
  referee_sentry_info_t si;
  memset(&si, 0, sizeof(si));
  si.sentry_info   = (uint32_t)REFEREE_SET(si.sentry_info, REFEREE_SENTRY_INFO_BUY_REVIVE_COST, 777U);
  si.sentry_info   = (uint32_t)REFEREE_SET(si.sentry_info, REFEREE_SENTRY_INFO_CAN_FREE_REVIVE, 1U);
  si.sentry_info_2 = (uint16_t)REFEREE_SET(si.sentry_info_2, REFEREE_SENTRY_INFO2_POSTURE, REFEREE_POSTURE_DEFENCE);
  si.sentry_info_3 = REFEREE_SET(si.sentry_info_3, REFEREE_SENTRY_INFO3_ENH_MOVE_REMAIN, 200U);
  CHECK_EQ(si.sentry_info, (777U << 21) | (1U << 19));
  CHECK_EQ(si.sentry_info_2, 2U << 12);
  CHECK(si.sentry_info_3 == (200ULL << 48));
  referee_parse(&ref, frame, pack(frame, REFEREE_CMD_SENTRY_INFO, &si, sizeof(si)), 0);
  const referee_sentry_info_t *rs = &referee_data(&ref)->sentry_info;
  CHECK_EQ(REFEREE_GET(rs->sentry_info, REFEREE_SENTRY_INFO_BUY_REVIVE_COST), 777);
  CHECK_EQ(REFEREE_GET(rs->sentry_info, REFEREE_SENTRY_INFO_CAN_FREE_REVIVE), 1);
  CHECK_EQ(REFEREE_GET(rs->sentry_info, REFEREE_SENTRY_INFO_CAN_BUY_REVIVE), 0);
  CHECK_EQ(REFEREE_GET(rs->sentry_info_2, REFEREE_SENTRY_INFO2_POSTURE), REFEREE_POSTURE_DEFENCE);
  CHECK_EQ(REFEREE_GET(rs->sentry_info_3, REFEREE_SENTRY_INFO3_ENH_MOVE_REMAIN), 200);
  // 写超宽的值被截断，不影响相邻位段
  CHECK_EQ(REFEREE_SET(0U, REFEREE_SENTRY_CMD_POSTURE, 0xFFU), 7U << 21);
}

static void test_chunking_and_noise(void)
{
  referee_t ref;
  stub_t    s;
  make(&ref, &s);

  uint8_t  stream[2048];
  size_t   n = 0;
  uint32_t x = 99U;

  referee_power_heat_data_t ph;
  memset(&ph, 0, sizeof(ph));
  int expected = 0;
  for (int k = 0; k < 40; ++k)
  {
    // 帧间噪声（含 SOF）
    for (int i = 0; i < (k % 5); ++i)
    {
      x           = x * 1103515245U + 12345U;
      stream[n++] = (i == 0) ? 0xA5U : (uint8_t)(x >> 16);
    }
    ph.buffer_energy = (uint16_t)(k + 1);
    n += pack(stream + n, REFEREE_CMD_POWER_HEAT_DATA, &ph, sizeof(ph));
    ++expected;
  }

  // 一个字节一个字节喂
  for (size_t i = 0; i < n; ++i)
  {
    referee_parse(&ref, &stream[i], 1, 0);
  }
  CHECK_EQ(referee_stats(&ref)->frames, expected);
  CHECK_EQ(referee_data(&ref)->power_heat_data.buffer_energy, 40);

  // 随机切块喂
  referee_init(&ref, NULL);
  size_t pos = 0;
  while (pos < n)
  {
    x            = x * 1103515245U + 12345U;
    size_t chunk = 1U + (x >> 16) % 61U;
    if (chunk > n - pos)
    {
      chunk = n - pos;
    }
    referee_parse(&ref, stream + pos, chunk, 0);
    pos += chunk;
  }
  CHECK_EQ(referee_stats(&ref)->frames, expected);
  CHECK_EQ(referee_stats(&ref)->rx_bytes, n);
}

static void test_resync(void)
{
  referee_t ref;
  stub_t    s;
  make(&ref, &s);

  uint8_t              good[64];
  referee_robot_pos_t  pos = {1.5f, 2.5f, 90.0f};
  const size_t         gn  = pack(good, REFEREE_CMD_ROBOT_POS, &pos, sizeof(pos));
  uint8_t              stream[512];
  size_t               n = 0;

  // ① 假 SOF：A5 后跟着另一帧的开头，帧头 CRC8 必然不对
  stream[n++] = 0xA5;
  stream[n++] = 0x05;
  memcpy(stream + n, good, gn);
  n += gn;
  // ② 截断帧（帧头合法、数据段只到一半）后面紧跟好帧：CRC16 失败后要在缓冲里找回好帧
  uint8_t      big[400];
  referee_robot_interaction_data_t ia;
  memset(&ia, 0x5A, sizeof(ia));
  const size_t bn = pack(big, REFEREE_CMD_ROBOT_INTERACTION, &ia, sizeof(ia));
  memcpy(stream + n, big, bn / 2);
  n += bn / 2;
  memcpy(stream + n, good, gn);
  n += gn;
  // ③ 数据段损坏
  memcpy(stream + n, good, gn);
  stream[n + 9] ^= 0xFFU;
  n += gn;
  // ④ 帧头 CRC 正确但长度超限
  uint8_t hdr[5] = {0xA5, 0xE8, 0x03, 0x00, 0x00}; // 1000
  referee_crc8_append(hdr, 5);
  memcpy(stream + n, hdr, 5);
  n += 5;
  memcpy(stream + n, good, gn);
  n += gn;

  referee_parse(&ref, stream, n, 0);
  const referee_stats_t *st = referee_stats(&ref);
  CHECK_EQ(st->frames, 3);
  CHECK(st->crc8_errors >= 1);
  CHECK(st->crc16_errors >= 2);
  CHECK_EQ(st->length_errors, 1);
  CHECK(referee_data(&ref)->robot_pos.angle == 90.0f);
  CHECK_EQ(ref.rx_fill, 0);
}

static void test_lengths_and_unknown(void)
{
  referee_t ref;
  stub_t    s;
  make(&ref, &s);
  uint8_t frame[256];

  // 已知命令码长度不对：按短的拷贝，其余清零
  const uint8_t short_buff[3] = {10, 0x34, 0x12};
  referee_parse(&ref, frame, pack(frame, REFEREE_CMD_BUFF, short_buff, sizeof(short_buff)), 0);
  CHECK_EQ(referee_stats(&ref)->size_mismatch, 1);
  CHECK_EQ(referee_data(&ref)->buff.recovery_buff, 10);
  CHECK_EQ(referee_data(&ref)->buff.cooling_buff, 0x1234);
  CHECK_EQ(referee_data(&ref)->buff.attack_buff, 0);
  referee_buff_t b;
  CHECK_EQ(referee_read(&ref, REFEREE_CMD_BUFF, &b, sizeof(b)), 3);

  // 变长 0x0301：短的不算长度错
  const uint8_t ia[10] = {0x00, 0x02, 3, 0, 4, 0, 'h', 'i', '!', 0};
  referee_parse(&ref, frame, pack(frame, REFEREE_CMD_ROBOT_INTERACTION, ia, sizeof(ia)), 5);
  CHECK_EQ(referee_stats(&ref)->size_mismatch, 1);
  CHECK_EQ(referee_cmd_len(&ref, REFEREE_CMD_ROBOT_INTERACTION), 10);
  CHECK_EQ(referee_data(&ref)->robot_interaction.header.data_cmd_id, 0x0200);
  CHECK_EQ(referee_data(&ref)->robot_interaction.header.sender_id, 3);
  CHECK_EQ(referee_data(&ref)->robot_interaction.user_data[1], 'i');

  // 未知命令码：只走回调
  const uint8_t blob[4] = {1, 2, 3, 4};
  referee_parse(&ref, frame, pack(frame, 0x0999, blob, sizeof(blob)), 0);
  CHECK_EQ(referee_stats(&ref)->unknown_cmds, 1);
  CHECK_EQ(s.last_cmd, 0x0999);
  CHECK_EQ(s.last_len, 4);

  // 空数据段
  referee_parse(&ref, frame, pack(frame, 0x0998, NULL, 0), 0);
  CHECK_EQ(s.last_cmd, 0x0998);
  CHECK_EQ(s.last_len, 0);
}

static void test_ring(void)
{
#if REFEREE_RX_RING_SIZE > 0
  referee_t ref;
  stub_t    s;
  make(&ref, &s);
  uint8_t                      frame[64];
  referee_projectile_allowance_t pa = {100, 0, 350, 0};
  const size_t                 n  = pack(frame, REFEREE_CMD_PROJECTILE_ALLOWANCE, &pa, sizeof(pa));

  // 多次跨越环形缓冲边界
  size_t pushed = 0;
  for (int k = 0; k < 200; ++k)
  {
    referee_rx_push(&ref, frame, 5);
    referee_rx_push(&ref, frame + 5, n - 5);
    pushed += n;
    if (k % 3 == 0)
    {
      referee_update(&ref, (uint32_t)k);
    }
  }
  referee_update(&ref, 1000U);
  CHECK_EQ(referee_stats(&ref)->frames, 200);
  CHECK_EQ(referee_stats(&ref)->ring_overflows, 0);
  CHECK_EQ(referee_data(&ref)->projectile_allowance.remaining_gold_coin, 350);
  CHECK(pushed > REFEREE_RX_RING_SIZE);

  // 溢出：放不下的丢掉并计数
  uint8_t junk[REFEREE_RX_RING_SIZE + 100];
  memset(junk, 0, sizeof(junk));
  referee_rx_push(&ref, junk, sizeof(junk));
  CHECK_EQ(referee_stats(&ref)->ring_overflows, 100);
  referee_update(&ref, 0);
  CHECK_EQ(ref.ring_head, ref.ring_tail);
#endif
}

/* ==================== */
/* ==================== 发 ==================== */

/** 用另一个实例把发出去的字节解析回来 */
static referee_t g_echo;
static stub_t    g_echo_stub;

static void echo_reset(void)
{
  make(&g_echo, &g_echo_stub);
}

static void test_send(void)
{
  referee_t ref;
  stub_t    s;
  make(&ref, &s);

  // 本机 ID 未知
  CHECK_EQ(referee_send_sentry_cmd(&ref, 1U), REFEREE_ERR_NOT_READY);
  CHECK_EQ(s.frames, 0);

  // 通用发送不需要 ID；seq 递增
  const uint8_t payload[3] = {1, 2, 3};
  CHECK_EQ(referee_send(&ref, 0x0310, payload, 3), REFEREE_OK);
  CHECK_EQ(referee_send(&ref, 0x0310, payload, 3), REFEREE_OK);
  CHECK_EQ(s.frames, 2);
  CHECK_EQ(s.buf[3], 0);
  CHECK_EQ(s.buf[12 + 3], 1);
  CHECK_EQ(referee_send(&ref, 0x0310, NULL, REFEREE_TX_DATA_MAX + 1), REFEREE_ERR_ARG);
  uint8_t big[REFEREE_TX_DATA_MAX + 1];
  memset(big, 0, sizeof(big));
  CHECK_EQ(referee_send(&ref, 0x0310, big, (uint16_t)sizeof(big)), REFEREE_ERR_TOO_LONG);

  // 写失败
  s.fail = true;
  CHECK_EQ(referee_send(&ref, 0x0310, payload, 3), REFEREE_ERR_IO);
  CHECK_EQ(referee_stats(&ref)->tx_errors, 1);
  s.fail = false;

  // 收到 0x0201 后：哨兵决策指令
  uint8_t                      frame[64];
  const referee_robot_status_t st = sample_status(REFEREE_ID_RED_SENTRY);
  referee_parse(&ref, frame, pack(frame, REFEREE_CMD_ROBOT_STATUS, &st, sizeof(st)), 0);
  s.len = 0;
  uint32_t cmd = 0;
  cmd          = (uint32_t)REFEREE_SET(cmd, REFEREE_SENTRY_CMD_CONFIRM_REVIVE, 1U);
  cmd          = (uint32_t)REFEREE_SET(cmd, REFEREE_SENTRY_CMD_EXCHANGE_ALLOWANCE, 300U);
  cmd          = (uint32_t)REFEREE_SET(cmd, REFEREE_SENTRY_CMD_POSTURE, REFEREE_POSTURE_ENH_ATTACK);
  CHECK_EQ(referee_send_sentry_cmd(&ref, cmd), REFEREE_OK);
  CHECK_EQ(s.len, 9 + 6 + 4);
  CHECK_EQ(s.buf[1], 10);
  CHECK_EQ(s.buf[5], 0x01);
  CHECK_EQ(s.buf[6], 0x03);
  CHECK_EQ(s.buf[7], 0x20); // 子内容 0x0120
  CHECK_EQ(s.buf[8], 0x01);
  CHECK_EQ(s.buf[9], 7); // sender
  CHECK_EQ(s.buf[10], 0);
  CHECK_EQ(s.buf[11], 0x80); // receiver 0x8080
  CHECK_EQ(s.buf[12], 0x80);
  const uint32_t wire = (uint32_t)s.buf[13] | ((uint32_t)s.buf[14] << 8) | ((uint32_t)s.buf[15] << 16) |
                        ((uint32_t)s.buf[16] << 24);
  CHECK_EQ(wire, cmd);
  CHECK(referee_crc16_verify(s.buf, s.len));

  // 解析回来
  echo_reset();
  referee_parse(&g_echo, s.buf, s.len, 0);
  CHECK_EQ(referee_stats(&g_echo)->frames, 1);
  CHECK_EQ(referee_cmd_len(&g_echo, REFEREE_CMD_ROBOT_INTERACTION), 10);
  CHECK_EQ(referee_data(&g_echo)->robot_interaction.header.receiver_id, REFEREE_ID_SERVER);

  // 机器人间通信与长度上限
  uint8_t msg[REFEREE_INTERACTION_USER_MAX + 1];
  memset(msg, 0x77, sizeof(msg));
  CHECK_EQ(referee_send_interaction(&ref, 0x0201, REFEREE_ID_RED_HERO, msg, REFEREE_INTERACTION_USER_MAX), REFEREE_OK);
  CHECK_EQ(referee_send_interaction(&ref, 0x0201, REFEREE_ID_RED_HERO, msg, sizeof(msg)), REFEREE_ERR_TOO_LONG);

  // 0x0307：自动填 sender_id
  referee_map_data_t path;
  memset(&path, 0, sizeof(path));
  path.intention = REFEREE_INTENTION_MOVE;
  path.delta_x[0] = -3;
  s.len           = 0;
  CHECK_EQ(referee_send_map_path(&ref, &path), REFEREE_OK);
  CHECK_EQ(s.len, 9 + 105);
  CHECK_EQ(s.buf[7 + 103], 7);
  CHECK_EQ((int8_t)s.buf[7 + 5], -3);

  // 0x0308
  const uint16_t text[2] = {0x54C8, 0x0041}; // "哈A"
  s.len                  = 0;
  CHECK_EQ(referee_send_custom_info(&ref, REFEREE_CLIENT_RED_AERIAL, text, 2), REFEREE_OK);
  CHECK_EQ(s.len, 9 + 34);
  CHECK_EQ(s.buf[7 + 2], 0x06);
  CHECK_EQ(s.buf[7 + 3], 0x01);
  CHECK_EQ(s.buf[7 + 4], 0xC8);
  CHECK_EQ(s.buf[7 + 5], 0x54);
  CHECK_EQ(s.buf[7 + 8], 0);

  // 哨兵没有选手端：UI 发不了
  const referee_figure_t line = referee_ui_line("L1", REFEREE_FIGURE_OP_ADD, 1, REFEREE_COLOR_GREEN, 2, 0, 0, 10, 10);
  CHECK_EQ(referee_ui_send_figures(&ref, &line, 1), REFEREE_ERR_NOT_READY);

  // 没有 write 回调
  referee_t ro;
  referee_init(&ro, NULL);
  CHECK_EQ(referee_send(&ro, 0x0310, payload, 3), REFEREE_ERR_NO_WRITER);
}

/* ==================== */
/* ==================== UI ==================== */

/** 协议表 1-27 原样的位段结构体（GCC 小端），作为编码的参照 */
typedef struct __attribute__((packed))
{
  uint8_t  figure_name[3];
  uint32_t operate_type : 3;
  uint32_t figure_type : 3;
  uint32_t layer : 4;
  uint32_t color : 4;
  uint32_t details_a : 9;
  uint32_t details_b : 9;
  uint32_t width : 10;
  uint32_t start_x : 11;
  uint32_t start_y : 11;
  uint32_t details_c : 10;
  uint32_t details_d : 11;
  uint32_t details_e : 11;
} doc_figure_t;

static void test_ui_encode(void)
{
  CHECK_EQ(sizeof(doc_figure_t), 15);

  referee_figure_t f = referee_ui_arc("ab", REFEREE_FIGURE_OP_MODIFY, 9, REFEREE_COLOR_WHITE, 1023, 1920, 1080, 359,
                                      270, 2047, 1234);
  f.details_c        = 1000;
  uint8_t out[15];
  referee_figure_encode(&f, out);

  doc_figure_t d;
  memset(&d, 0, sizeof(d));
  d.figure_name[0] = 'a';
  d.figure_name[1] = 'b';
  d.operate_type   = 2;
  d.figure_type    = 4;
  d.layer          = 9;
  d.color          = 8;
  d.details_a      = 359;
  d.details_b      = 270;
  d.width          = 1023;
  d.start_x        = 1920;
  d.start_y        = 1080;
  d.details_c      = 1000;
  d.details_d      = 2047;
  d.details_e      = 1234;
  CHECK(memcmp(out, &d, 15) == 0);

  referee_figure_t back;
  referee_figure_decode(out, &back);
  CHECK(memcmp(&back, &f, sizeof(f)) == 0);

  // 整数 / 浮点值占满配置 3 的 32 位
  referee_figure_t i = referee_ui_int("n", REFEREE_FIGURE_OP_ADD, 0, REFEREE_COLOR_TEAM, 20, 2, 100, 100, -123456789);
  CHECK_EQ(referee_figure_get_value(&i), -123456789);
  referee_figure_encode(&i, out);
  CHECK_EQ((int32_t)((uint32_t)out[11] | ((uint32_t)out[12] << 8) | ((uint32_t)out[13] << 16) |
                     ((uint32_t)out[14] << 24)),
           -123456789);
  referee_figure_t fl = referee_ui_float("f", REFEREE_FIGURE_OP_ADD, 0, REFEREE_COLOR_TEAM, 20, 2, 0, 0, -1.2345f);
  CHECK_EQ(referee_figure_get_value(&fl), -1235);
  CHECK_EQ(fl.details_a, 20);
  CHECK_EQ(fl.type, REFEREE_FIGURE_FLOAT);
}

static void test_ui_send(void)
{
  referee_t ref;
  stub_t    s;
  make(&ref, &s);
  uint8_t                      frame[64];
  const referee_robot_status_t st = sample_status(REFEREE_ID_BLUE_HERO);
  referee_parse(&ref, frame, pack(frame, REFEREE_CMD_ROBOT_STATUS, &st, sizeof(st)), 0);

  referee_figure_t figs[8];
  for (int k = 0; k < 8; ++k)
  {
    figs[k] = referee_ui_circle("c", REFEREE_FIGURE_OP_ADD, 2, REFEREE_COLOR_CYAN, 3, 960, 540, (uint16_t)(10 * k));
  }

  const struct
  {
    size_t   count;
    uint16_t sub;
    uint16_t len;
  } cases[] = {{1, 0x0101, 15}, {2, 0x0102, 30}, {3, 0x0103, 75}, {5, 0x0103, 75}, {6, 0x0104, 105}, {7, 0x0104, 105}};
  for (size_t c = 0; c < sizeof(cases) / sizeof(cases[0]); ++c)
  {
    s.len = 0;
    CHECK_EQ(referee_ui_send_figures(&ref, figs, cases[c].count), REFEREE_OK);
    CHECK_EQ(s.len, 9 + 6 + cases[c].len);
    CHECK_EQ(s.buf[7] | (s.buf[8] << 8), cases[c].sub);
    CHECK_EQ(s.buf[9] | (s.buf[10] << 8), 101);
    CHECK_EQ(s.buf[11] | (s.buf[12] << 8), 0x0165);
    // 补位的图形是全 0（空操作）
    for (size_t k = cases[c].count; k < cases[c].len / 15U; ++k)
    {
      for (size_t b = 0; b < 15; ++b)
      {
        CHECK_EQ(s.buf[13 + k * 15 + b], 0);
      }
    }
    referee_figure_t back;
    referee_figure_decode(s.buf + 13 + (cases[c].count - 1) * 15, &back);
    CHECK_EQ(back.details_c, 10 * (cases[c].count - 1));
  }
  CHECK_EQ(referee_ui_send_figures(&ref, figs, 8), REFEREE_ERR_ARG);
  CHECK_EQ(referee_ui_send_figures(&ref, figs, 0), REFEREE_ERR_ARG);

  // 字符
  s.len                  = 0;
  const referee_figure_t t = referee_ui_text("txt", REFEREE_FIGURE_OP_ADD, 3, REFEREE_COLOR_YELLOW, 20, 2, 100, 800);
  CHECK_EQ(referee_ui_send_text(&ref, &t, "POWER"), REFEREE_OK);
  CHECK_EQ(s.len, 9 + 6 + 45);
  CHECK_EQ(s.buf[7] | (s.buf[8] << 8), 0x0110);
  referee_figure_t back;
  referee_figure_decode(s.buf + 13, &back);
  CHECK_EQ(back.type, REFEREE_FIGURE_CHAR);
  CHECK_EQ(back.details_a, 20);
  CHECK_EQ(back.details_b, 5);
  CHECK(memcmp(s.buf + 13 + 15, "POWER", 5) == 0);
  CHECK_EQ(s.buf[13 + 15 + 5], 0);

  // 删除图层
  s.len = 0;
  CHECK_EQ(referee_ui_send_delete_layer(&ref, REFEREE_LAYER_DELETE_ALL, 0), REFEREE_OK);
  CHECK_EQ(s.len, 9 + 6 + 2);
  CHECK_EQ(s.buf[13], 2);
}

static void test_ids(void)
{
  CHECK_EQ(referee_client_id_of(1), 0x0101);
  CHECK_EQ(referee_client_id_of(3), 0x0103);
  CHECK_EQ(referee_client_id_of(6), 0x0106);
  CHECK_EQ(referee_client_id_of(101), 0x0165);
  CHECK_EQ(referee_client_id_of(105), 0x0169);
  CHECK_EQ(referee_client_id_of(106), 0x016A);
  CHECK_EQ(referee_client_id_of(2), 0);
  CHECK_EQ(referee_client_id_of(7), 0);
  CHECK_EQ(referee_client_id_of(107), 0);
  CHECK_EQ(referee_client_id_of(0), 0);
  CHECK(referee_id_is_red(7) && !referee_id_is_blue(7));
  CHECK(referee_id_is_blue(107) && !referee_id_is_red(107));
}

int main(void)
{
  test_crc();
  test_roundtrip();
  test_bitfield_layout();
  test_chunking_and_noise();
  test_resync();
  test_lengths_and_unknown();
  test_ring();
  test_send();
  test_ui_encode();
  test_ui_send();
  test_ids();
  printf("referee_test: %d 项检查，%d 项失败\n", g_checks, g_failures);
  return g_failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}

/* ==================== */
