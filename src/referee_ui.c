/**
 * @file referee_ui.c
 * @brief 选手端 UI 图形的编码与发送
 *
 * @details 线上布局（表 1-27，各配置字小端）：
 *   byte 0~2   图形名
 *   byte 3~6   配置 1：op[0:3] type[3:6] layer[6:10] color[10:14] details_a[14:23] details_b[23:32]
 *   byte 7~10  配置 2：width[0:10] start_x[10:21] start_y[21:32]
 *   byte 11~14 配置 3：details_c[0:10] details_d[10:21] details_e[21:32]
 */

#include "referee/referee_ui.h"

#include <string.h>

#include "referee_internal.h"

#define BITS(v, width) ((uint32_t)(v) & (((uint32_t)1U << (width)) - 1U))

void referee_figure_encode(const referee_figure_t *fig, uint8_t out[REFEREE_FIGURE_LEN])
{
  if (fig == NULL || out == NULL)
  {
    return;
  }
  const uint32_t cfg1 = BITS(fig->op, 3) | (BITS(fig->type, 3) << 3) | (BITS(fig->layer, 4) << 6) |
                        (BITS(fig->color, 4) << 10) | (BITS(fig->details_a, 9) << 14) |
                        (BITS(fig->details_b, 9) << 23);
  const uint32_t cfg2 = BITS(fig->width, 10) | (BITS(fig->start_x, 11) << 10) | (BITS(fig->start_y, 11) << 21);
  const uint32_t cfg3 =
    BITS(fig->details_c, 10) | (BITS(fig->details_d, 11) << 10) | (BITS(fig->details_e, 11) << 21);
  memcpy(out, fig->name, 3);
  referee_put_u32(out + 3, cfg1);
  referee_put_u32(out + 7, cfg2);
  referee_put_u32(out + 11, cfg3);
}

void referee_figure_decode(const uint8_t in[REFEREE_FIGURE_LEN], referee_figure_t *fig)
{
  if (in == NULL || fig == NULL)
  {
    return;
  }
  const uint32_t cfg1 = referee_get_u32(in + 3);
  const uint32_t cfg2 = referee_get_u32(in + 7);
  const uint32_t cfg3 = referee_get_u32(in + 11);
  memcpy(fig->name, in, 3);
  fig->op        = (uint8_t)BITS(cfg1, 3);
  fig->type      = (uint8_t)BITS(cfg1 >> 3, 3);
  fig->layer     = (uint8_t)BITS(cfg1 >> 6, 4);
  fig->color     = (uint8_t)BITS(cfg1 >> 10, 4);
  fig->details_a = (uint16_t)BITS(cfg1 >> 14, 9);
  fig->details_b = (uint16_t)BITS(cfg1 >> 23, 9);
  fig->width     = (uint16_t)BITS(cfg2, 10);
  fig->start_x   = (uint16_t)BITS(cfg2 >> 10, 11);
  fig->start_y   = (uint16_t)BITS(cfg2 >> 21, 11);
  fig->details_c = (uint16_t)BITS(cfg3, 10);
  fig->details_d = (uint16_t)BITS(cfg3 >> 10, 11);
  fig->details_e = (uint16_t)BITS(cfg3 >> 21, 11);
}

void referee_figure_set_value(referee_figure_t *fig, int32_t value)
{
  if (fig == NULL)
  {
    return;
  }
  const uint32_t u = (uint32_t)value;
  fig->details_c   = (uint16_t)BITS(u, 10);
  fig->details_d   = (uint16_t)BITS(u >> 10, 11);
  fig->details_e   = (uint16_t)BITS(u >> 21, 11);
}

int32_t referee_figure_get_value(const referee_figure_t *fig)
{
  if (fig == NULL)
  {
    return 0;
  }
  const uint32_t u = BITS(fig->details_c, 10) | (BITS(fig->details_d, 11) << 10) | (BITS(fig->details_e, 11) << 21);
  return (int32_t)u;
}

/* ==================== 图形构造 ==================== */

static referee_figure_t base(const char *name, referee_figure_op_t op, referee_figure_type_t type, uint8_t layer,
                             referee_color_t color, uint16_t width, uint16_t x, uint16_t y)
{
  referee_figure_t f;
  memset(&f, 0, sizeof(f));
  if (name != NULL)
  {
    for (unsigned i = 0; i < 3U && name[i] != '\0'; ++i)
    {
      f.name[i] = (uint8_t)name[i];
    }
  }
  f.op      = (uint8_t)op;
  f.type    = (uint8_t)type;
  f.layer   = layer;
  f.color   = (uint8_t)color;
  f.width   = width;
  f.start_x = x;
  f.start_y = y;
  return f;
}

referee_figure_t referee_ui_line(const char *name, referee_figure_op_t op, uint8_t layer, referee_color_t color,
                                 uint16_t width, uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1)
{
  referee_figure_t f = base(name, op, REFEREE_FIGURE_LINE, layer, color, width, x0, y0);
  f.details_d        = x1;
  f.details_e        = y1;
  return f;
}

referee_figure_t referee_ui_rect(const char *name, referee_figure_op_t op, uint8_t layer, referee_color_t color,
                                 uint16_t width, uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1)
{
  referee_figure_t f = base(name, op, REFEREE_FIGURE_RECT, layer, color, width, x0, y0);
  f.details_d        = x1;
  f.details_e        = y1;
  return f;
}

referee_figure_t referee_ui_circle(const char *name, referee_figure_op_t op, uint8_t layer, referee_color_t color,
                                   uint16_t width, uint16_t cx, uint16_t cy, uint16_t radius)
{
  referee_figure_t f = base(name, op, REFEREE_FIGURE_CIRCLE, layer, color, width, cx, cy);
  f.details_c        = radius;
  return f;
}

referee_figure_t referee_ui_ellipse(const char *name, referee_figure_op_t op, uint8_t layer, referee_color_t color,
                                    uint16_t width, uint16_t cx, uint16_t cy, uint16_t rx, uint16_t ry)
{
  referee_figure_t f = base(name, op, REFEREE_FIGURE_ELLIPSE, layer, color, width, cx, cy);
  f.details_d        = rx;
  f.details_e        = ry;
  return f;
}

referee_figure_t referee_ui_arc(const char *name, referee_figure_op_t op, uint8_t layer, referee_color_t color,
                                uint16_t width, uint16_t cx, uint16_t cy, uint16_t start_deg, uint16_t end_deg,
                                uint16_t rx, uint16_t ry)
{
  referee_figure_t f = base(name, op, REFEREE_FIGURE_ARC, layer, color, width, cx, cy);
  f.details_a        = start_deg;
  f.details_b        = end_deg;
  f.details_d        = rx;
  f.details_e        = ry;
  return f;
}

referee_figure_t referee_ui_float(const char *name, referee_figure_op_t op, uint8_t layer, referee_color_t color,
                                  uint16_t font_size, uint16_t width, uint16_t x, uint16_t y, float value)
{
  referee_figure_t f      = base(name, op, REFEREE_FIGURE_FLOAT, layer, color, width, x, y);
  const float      scaled = value * 1000.0f;
  int32_t          v;
  if (scaled >= 2147483647.0f)
  {
    v = INT32_MAX;
  }
  else if (scaled <= -2147483648.0f)
  {
    v = INT32_MIN;
  }
  else
  {
    v = (int32_t)(scaled >= 0.0f ? scaled + 0.5f : scaled - 0.5f);
  }
  f.details_a = font_size;
  referee_figure_set_value(&f, v);
  return f;
}

referee_figure_t referee_ui_int(const char *name, referee_figure_op_t op, uint8_t layer, referee_color_t color,
                                uint16_t font_size, uint16_t width, uint16_t x, uint16_t y, int32_t value)
{
  referee_figure_t f = base(name, op, REFEREE_FIGURE_INT, layer, color, width, x, y);
  f.details_a        = font_size;
  referee_figure_set_value(&f, value);
  return f;
}

referee_figure_t referee_ui_text(const char *name, referee_figure_op_t op, uint8_t layer, referee_color_t color,
                                 uint16_t font_size, uint16_t width, uint16_t x, uint16_t y)
{
  referee_figure_t f = base(name, op, REFEREE_FIGURE_CHAR, layer, color, width, x, y);
  f.details_a        = font_size;
  return f;
}

referee_figure_t referee_ui_delete(const char *name, uint8_t layer)
{
  return base(name, REFEREE_FIGURE_OP_DELETE, REFEREE_FIGURE_LINE, layer, REFEREE_COLOR_TEAM, 0U, 0U, 0U);
}

/* ==================== */
/* ==================== 发送 ==================== */

/** @return 本机选手端 ID；不知道本机 ID 或没有选手端返回 0 */
static uint16_t own_client(const referee_t *ref)
{
  return referee_client_id_of(referee_robot_id(ref));
}

referee_status_t referee_ui_send_figures(referee_t *ref, const referee_figure_t *figs, size_t count)
{
  if (ref == NULL || figs == NULL || count == 0U || count > 7U)
  {
    return REFEREE_ERR_ARG;
  }
  const uint16_t client = own_client(ref);
  if (client == 0U)
  {
    return REFEREE_ERR_NOT_READY;
  }

  size_t   slots;
  uint16_t sub;
  if (count == 1U)
  {
    slots = 1U;
    sub   = REFEREE_SUB_FIGURE_1;
  }
  else if (count == 2U)
  {
    slots = 2U;
    sub   = REFEREE_SUB_FIGURE_2;
  }
  else if (count <= 5U)
  {
    slots = 5U;
    sub   = REFEREE_SUB_FIGURE_5;
  }
  else
  {
    slots = 7U;
    sub   = REFEREE_SUB_FIGURE_7;
  }

  uint8_t *p = referee_interaction_payload(ref);
  memset(p, 0, slots * REFEREE_FIGURE_LEN); // 补位的图形全 0 = 空操作
  for (size_t i = 0; i < count; ++i)
  {
    referee_figure_encode(&figs[i], p + i * REFEREE_FIGURE_LEN);
  }
  return referee_interaction_commit(ref, sub, client, (uint16_t)(slots * REFEREE_FIGURE_LEN));
}

referee_status_t referee_ui_send_text(referee_t *ref, const referee_figure_t *fig, const char *text)
{
  if (ref == NULL || fig == NULL)
  {
    return REFEREE_ERR_ARG;
  }
  const uint16_t client = own_client(ref);
  if (client == 0U)
  {
    return REFEREE_ERR_NOT_READY;
  }

  size_t len = 0U;
  if (text != NULL)
  {
    while (len < REFEREE_CHARACTER_MAX && text[len] != '\0')
    {
      ++len;
    }
  }

  referee_figure_t f = *fig;
  f.type             = REFEREE_FIGURE_CHAR;
  f.details_b        = (uint16_t)len;

  uint8_t *p = referee_interaction_payload(ref);
  referee_figure_encode(&f, p);
  memset(p + REFEREE_FIGURE_LEN, 0, REFEREE_CHARACTER_MAX);
  if (len > 0U)
  {
    memcpy(p + REFEREE_FIGURE_LEN, text, len);
  }
  return referee_interaction_commit(ref, REFEREE_SUB_CHARACTER, client,
                                    (uint16_t)sizeof(referee_ext_client_custom_character_t));
}

referee_status_t referee_ui_send_delete_layer(referee_t *ref, referee_layer_delete_type_t type, uint8_t layer)
{
  if (ref == NULL)
  {
    return REFEREE_ERR_ARG;
  }
  const uint16_t client = own_client(ref);
  if (client == 0U)
  {
    return REFEREE_ERR_NOT_READY;
  }
  uint8_t *p = referee_interaction_payload(ref);
  p[0]       = (uint8_t)type;
  p[1]       = layer;
  return referee_interaction_commit(ref, REFEREE_SUB_LAYER_DELETE, client,
                                    (uint16_t)sizeof(referee_interaction_layer_delete_t));
}

/* ==================== */
