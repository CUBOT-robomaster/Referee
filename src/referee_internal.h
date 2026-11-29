/**
 * @file referee_internal.h
 * @brief 库内部共用（不对外安装）：直接在发送缓冲里组 0x0301 的内容，省一次拷贝
 */

#ifndef REFEREE_INTERNAL_H
#define REFEREE_INTERNAL_H

#include "referee/referee.h"

/** @brief 0x0301 内容数据段在发送缓冲里的位置（帧头 5 + 命令码 2 + 交互头 6 之后） */
static inline uint8_t *referee_interaction_payload(referee_t *ref)
{
  return ref->tx_buf + REFEREE_HEADER_LEN + REFEREE_CMD_LEN + REFEREE_INTERACTION_HEADER_LEN;
}

/** @brief 内容已经写在 referee_interaction_payload() 处，补交互头、拼帧并发出 */
referee_status_t referee_interaction_commit(referee_t *ref, uint16_t sub_cmd_id, uint16_t receiver_id, uint16_t len);

static inline void referee_put_u16(uint8_t *p, uint16_t v)
{
  p[0] = (uint8_t)(v & 0xFFU);
  p[1] = (uint8_t)(v >> 8);
}

static inline void referee_put_u32(uint8_t *p, uint32_t v)
{
  p[0] = (uint8_t)(v & 0xFFU);
  p[1] = (uint8_t)((v >> 8) & 0xFFU);
  p[2] = (uint8_t)((v >> 16) & 0xFFU);
  p[3] = (uint8_t)(v >> 24);
}

static inline uint16_t referee_get_u16(const uint8_t *p)
{
  return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}

static inline uint32_t referee_get_u32(const uint8_t *p)
{
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

#endif /* REFEREE_INTERNAL_H */
