/**
 * @file referee_ui.h
 * @brief 选手端自定义 UI（0x0301 子内容 0x0100 ~ 0x0104、0x0110）
 *
 * @details
 * - referee_figure_t 是图形的“解开”形式，referee_figure_encode() 按表 1-27 用移位编码成 15 字节，
 *   不依赖编译器的位段布局。下面的 referee_ui_xxx() 按表 1-28 填好各类图形的 details 字段。
 * - 屏幕坐标：(0, 0) 左下角，(1920, 1080) 右上角；角度 0° 指 12 点方向、顺时针。
 * - 发给本机对应的选手端（接收者 ID 由 0x0201 的本机 ID 推出），收到 0x0201 之前返回 REFEREE_ERR_NOT_READY。
 *   哨兵没有选手端，哨兵车上调这些发送函数同样返回 REFEREE_ERR_NOT_READY。
 * - 每调一次发送就是一包 0x0301，占 30 Hz 上行额度；一次最多 7 个图形，多了请分批、自己排队。
 */

#ifndef REFEREE_UI_H
#define REFEREE_UI_H

#include "referee/referee.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct
{
  uint8_t  name[3];   /**< 图形名（删除、修改时的索引） */
  uint8_t  op;        /**< referee_figure_op_t，3 位 */
  uint8_t  type;      /**< referee_figure_type_t，3 位 */
  uint8_t  layer;     /**< 图层 0~9，4 位 */
  uint8_t  color;     /**< referee_color_t，4 位 */
  uint16_t details_a; /**< 9 位 */
  uint16_t details_b; /**< 9 位 */
  uint16_t width;     /**< 线宽，10 位；建议字体大小 : 线宽 = 10 : 1 */
  uint16_t start_x;   /**< 起点 / 圆心 x，11 位 */
  uint16_t start_y;   /**< 起点 / 圆心 y，11 位 */
  uint16_t details_c; /**< 10 位 */
  uint16_t details_d; /**< 11 位 */
  uint16_t details_e; /**< 11 位 */
} referee_figure_t;

/** @brief 编码成 15 字节线上格式（超出位宽的高位截掉） */
void referee_figure_encode(const referee_figure_t *fig, uint8_t out[REFEREE_FIGURE_LEN]);

/** @brief 从 15 字节线上格式解码 */
void referee_figure_decode(const uint8_t in[REFEREE_FIGURE_LEN], referee_figure_t *fig);

/** @brief 整型 / 浮点图形的 32 位数值（details_c | d | e 拼成的 int32） */
void    referee_figure_set_value(referee_figure_t *fig, int32_t value);
int32_t referee_figure_get_value(const referee_figure_t *fig);

/* ==================== 图形构造（name 取前 3 个字符，不足补 0） ==================== */

referee_figure_t referee_ui_line(const char *name, referee_figure_op_t op, uint8_t layer, referee_color_t color,
                                 uint16_t width, uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1);

/** @brief 矩形：(x0, y0) 起点，(x1, y1) 对角顶点 */
referee_figure_t referee_ui_rect(const char *name, referee_figure_op_t op, uint8_t layer, referee_color_t color,
                                 uint16_t width, uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1);

referee_figure_t referee_ui_circle(const char *name, referee_figure_op_t op, uint8_t layer, referee_color_t color,
                                   uint16_t width, uint16_t cx, uint16_t cy, uint16_t radius);

referee_figure_t referee_ui_ellipse(const char *name, referee_figure_op_t op, uint8_t layer, referee_color_t color,
                                    uint16_t width, uint16_t cx, uint16_t cy, uint16_t rx, uint16_t ry);

/** @brief 圆弧：start_deg → end_deg（0° 为 12 点方向，顺时针），rx / ry 为半轴长 */
referee_figure_t referee_ui_arc(const char *name, referee_figure_op_t op, uint8_t layer, referee_color_t color,
                                uint16_t width, uint16_t cx, uint16_t cy, uint16_t start_deg, uint16_t end_deg,
                                uint16_t rx, uint16_t ry);

/** @brief 浮点数：显示 value（按 ×1000 四舍五入成整数发送，显示 3 位小数） */
referee_figure_t referee_ui_float(const char *name, referee_figure_op_t op, uint8_t layer, referee_color_t color,
                                  uint16_t font_size, uint16_t width, uint16_t x, uint16_t y, float value);

referee_figure_t referee_ui_int(const char *name, referee_figure_op_t op, uint8_t layer, referee_color_t color,
                                uint16_t font_size, uint16_t width, uint16_t x, uint16_t y, int32_t value);

/** @brief 字符图形的配置；字符长度在 referee_ui_send_text() 里按实际文本填 */
referee_figure_t referee_ui_text(const char *name, referee_figure_op_t op, uint8_t layer, referee_color_t color,
                                 uint16_t font_size, uint16_t width, uint16_t x, uint16_t y);

/** @brief 删除指定名字的图形 */
referee_figure_t referee_ui_delete(const char *name, uint8_t layer);

/* ==================== */
/* ==================== 发送（发给本机选手端） ==================== */

/**
 * @brief 发 1 ~ 7 个图形：按个数选 0x0101 / 0x0102 / 0x0103 / 0x0104，不足的位置补空操作
 * @return count 为 0 或 > 7 返回 REFEREE_ERR_ARG
 */
referee_status_t referee_ui_send_figures(referee_t *ref, const referee_figure_t *figs, size_t count);

/**
 * @brief 0x0110 字符图形：fig 一般来自 referee_ui_text()；text 最多 30 字节（超出截断），details_b 自动填长度
 */
referee_status_t referee_ui_send_text(referee_t *ref, const referee_figure_t *fig, const char *text);

/** @brief 0x0100 删除图层：type 为 REFEREE_LAYER_DELETE_LAYER 时删 layer（0~9），DELETE_ALL 时删全部 */
referee_status_t referee_ui_send_delete_layer(referee_t *ref, referee_layer_delete_type_t type, uint8_t layer);

/* ==================== */

#ifdef __cplusplus
}
#endif

#endif /* REFEREE_UI_H */
