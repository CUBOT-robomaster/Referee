# referee — RoboMaster 裁判系统串口协议库

对应《RoboMaster 2027 机甲大师高校系列赛通信协议 V1.0.0（2026-10-29）》第 1 章「串口协议」。
纯 C11，不依赖串口驱动、RTOS 和 HAL：字节怎么进来、帧怎么发出去、时间怎么取，都由上层给。

| 文件 | 内容 |
| --- | --- |
| `include/referee/referee_protocol.h` | 命令码、ID、全部数据段结构体（packed，带长度静态断言）、位段描述符 |
| `include/referee/referee.h` | 实例 `referee_t`：拆帧 / 校验 / 存储 / 查询 / 发送 |
| `include/referee/referee_ui.h` | 选手端 UI 图形（0x0100 ~ 0x0104、0x0110）的编码与发送 |
| `include/referee/referee_crc.h` | 附录一的 CRC8 / CRC16 |
| `include/referee/referee_conf.h` | 编译期配置（缓冲大小、环形缓冲、离线时间） |

第 2 章「自定义终端协议」（MQTT + Protobuf，自定义终端 ↔ 服务器）不经过机器人串口，本库不涉及；
图传链路上的 0x0310 / 0x0311 帧格式与常规链路相同，用同一套接口（另开一个实例接图传串口，921600 baud）。

## 接入

```cmake
add_subdirectory(path/to/referee)
target_link_libraries(<固件目标> referee)
# 改配置必须 PUBLIC（宏决定 referee_t 的大小），例如串口驱动自带缓冲时不要环形缓冲：
target_compile_definitions(referee PUBLIC REFEREE_RX_RING_SIZE=0)
```

## 用法

```c
#include "referee/referee.h"
#include "referee/referee_ui.h"

static referee_t ref;

static bool uart_write(void *user, const uint8_t *data, size_t len); // 交给串口驱动，全部入队返回 true
static void lock(void *user)   { taskENTER_CRITICAL(); }             // 可选：别的任务也要读数据时
static void unlock(void *user) { taskEXIT_CRITICAL(); }

void referee_setup(void)
{
  const referee_config_t cfg = {.write = uart_write, .lock = lock, .unlock = unlock};
  referee_init(&ref, &cfg);
}

/* 方式一：驱动自己有缓冲，在任务里读字节 */
void referee_task(void)
{
  uint8_t buf[64];
  for (;;)
  {
    size_t n = uart_read(buf, sizeof(buf), 10 /* ms */);
    referee_parse(&ref, buf, n, now_ms());
  }
}

/* 方式二：中断里投字节，任务里周期 update */
void uart_rx_isr(const uint8_t *data, size_t n) { referee_rx_push(&ref, data, n); }
void referee_task_1khz(void)                    { referee_update(&ref, now_ms()); }
```

读数据（任意任务）：

```c
referee_power_heat_data_t ph;
if (referee_read(&ref, REFEREE_CMD_POWER_HEAT_DATA, &ph, sizeof(ph)) > 0) { /* ph.buffer_energy … */ }
bool fresh = referee_cmd_age_ms(&ref, REFEREE_CMD_ROBOT_STATUS, now_ms()) < 300;
bool online = referee_is_online(&ref, now_ms());
```

位段字段（0x0101、0x020D、0x0120 …）用描述符取写：

```c
const referee_sentry_info_t *si = &referee_data(&ref)->sentry_info;
unsigned cost = (unsigned)REFEREE_GET(si->sentry_info, REFEREE_SENTRY_INFO_BUY_REVIVE_COST);

uint32_t cmd = 0;
cmd = (uint32_t)REFEREE_SET(cmd, REFEREE_SENTRY_CMD_CONFIRM_REVIVE, 1);
cmd = (uint32_t)REFEREE_SET(cmd, REFEREE_SENTRY_CMD_POSTURE, REFEREE_POSTURE_DEFENCE);
referee_send_sentry_cmd(&ref, cmd);   // 0x0301 / 0x0120 → 服务器 0x8080
```

UI（发给本机选手端，需要先收到 0x0201）：

```c
referee_figure_t figs[2] = {
  referee_ui_line("L0", REFEREE_FIGURE_OP_ADD, 1, REFEREE_COLOR_GREEN, 2, 960, 300, 960, 700),
  referee_ui_float("P0", REFEREE_FIGURE_OP_ADD, 1, REFEREE_COLOR_YELLOW, 20, 2, 100, 800, 12.5f),
};
referee_ui_send_figures(&ref, figs, 2);   // 自动选 0x0102
```

## 约定

- **线程**：`referee_parse` / `referee_update` / `referee_send*` 必须在同一个任务里调（共用拆帧、发送缓冲）；
  `referee_rx_push` 可以在中断里调（单生产者）；别的任务用 `referee_read()` 读（在 lock / unlock 之间拷贝）。
  `on_frame` 回调在解析它的任务里执行，回调里可以发送，但不能再调 `referee_parse`。
- **时间**：`now_ms` 由调用方传，任意单调毫秒计数，允许 32 位回绕。
- **容错**：任何校验失败只丢一个字节、从下一个 SOF 重新对齐；统计见 `referee_stats()`。
  已知命令码长度与协议不符时按较短的拷贝、其余清零，并计入 `size_mismatch`（协议改版时容易发现）。
- **限速**：库不限速。0x0301 整体 ≤ 30 Hz，0x0305 ≤ 5 Hz，0x0307 ≤ 1 Hz，0x0308 ≤ 3 Hz，0x0310 ≤ 50 Hz。
- **0x0303** 一次触发会连发 5 次再 1 Hz 重发，事件型处理要自己去重。
- **0x0202**：2027 协议起底盘电压 / 电流 / 功率是保留位，裁判系统只给缓冲能量。

## 测试

```bash
cmake -S . -B build && cmake --build build && ctest --test-dir build --output-on-failure
```

测试覆盖：CRC 与逐位算法 / 标准校验值对照、任意切分的字节流、噪声与假 SOF、截断帧后的重新对齐、
长度错误、环形缓冲回绕与溢出、时间回绕、各发送接口的线上字节，以及 UI 编码与协议原文位段结构体逐字节对照。
