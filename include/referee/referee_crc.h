/**
 * @file referee_crc.h
 * @brief 裁判系统协议的 CRC8（帧头）与 CRC16（整包），与协议附录一的示例代码结果一致
 */

#ifndef REFEREE_CRC_H
#define REFEREE_CRC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define REFEREE_CRC8_INIT  0xFFU
#define REFEREE_CRC16_INIT 0xFFFFU

/** @brief 计算 CRC8（可分段：上一段的结果作为下一段的 crc） */
uint8_t referee_crc8(const uint8_t *data, size_t len, uint8_t crc);

/** @brief 计算 CRC16（可分段） */
uint16_t referee_crc16(const uint8_t *data, size_t len, uint16_t crc);

/** @brief 校验末尾 1 字节 CRC8（len 含校验字节） */
bool referee_crc8_verify(const uint8_t *data, size_t len);

/** @brief 把 CRC8 写到末尾 1 字节（len 含校验字节） */
void referee_crc8_append(uint8_t *data, size_t len);

/** @brief 校验末尾 2 字节 CRC16（小端，len 含校验字节） */
bool referee_crc16_verify(const uint8_t *data, size_t len);

/** @brief 把 CRC16 小端写到末尾 2 字节（len 含校验字节） */
void referee_crc16_append(uint8_t *data, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* REFEREE_CRC_H */
