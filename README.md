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

接入分四步：把代码放进工程 → 加入编译 → （可选）改配置 → 接上串口和时间。
库只用到 `memcpy` / `memset` / `memmove`，不需要堆、不需要 RTOS，MicroLIB / newlib-nano 都可以。

### 1. 把代码放进工程

两种方式任选一种。只是想用、不打算跟着更新，选方式 B 最简单。

#### 方式 A：git submodule（推荐：能跟着库更新，版本有记录）

submodule 就是“在自己的仓库里记下另一个仓库的某个提交”。你的仓库只保存一个路径和一个提交号，
库的文件仍然在库自己的仓库里。下面的命令都在**你的工程仓库根目录**执行，`<路径>` 换成想放的位置，例如 `User/referee`。

```bash
# 第一次加入（只需要做一次）
git submodule add https://github.com/CUBOT-robomaster/Referee.git <路径>
git commit -m "加入裁判系统库"          # 会提交 .gitmodules 和 <路径> 这两项

# 队友第一次拉你的工程：clone 时带上 --recurse-submodules
git clone --recurse-submodules <你的工程地址>
# 已经 clone 过、但 <路径> 是空目录：补一次
git submodule update --init

# 以后要升级库到最新版
cd <路径> && git pull origin main && cd -
git add <路径> && git commit -m "升级裁判系统库"   # 记下新的提交号，队友拉取后执行 git submodule update
```

注意：

- 别人 `git pull` 你的工程后，库**不会**自动跟着变，要再执行一次 `git submodule update`。
- 子模块目录里平时处在“分离头指针（detached HEAD）”状态，这是正常的。
- **不要直接改子模块里的文件**：改了也不会进你的仓库，别人拉不到。要定制就用下面第 3 步的宏；
  确实要改库，在子模块目录里切到 `main`、提交并推送到库的仓库，再回到工程里 `git add <路径>` 提交。
- Keil / CubeIDE 只看磁盘上的文件，和用不用 submodule 无关；第 2 步照常添加即可。

#### 方式 B：直接拷贝

在 GitHub 页面点 **Code → Download ZIP**（或者从别的工程里拷），只需要 `include/` 和 `src/` 两个目录
（`tests/` 是主机测试，不用拷）。建议在工程里记一下拷的是哪个提交，方便以后对照升级。

### 2. 加入编译

不管用什么工具，要做的事都一样：

- 编译 `src/` 下的 **3 个 .c**：`referee.c`、`referee_crc.c`、`referee_ui.c`
- 头文件路径加 **`<路径>/include`**（注意是 `include` 这一层，不是 `include/referee`）
- 代码里这样包含：`#include "referee/referee.h"`（画 UI 再加 `#include "referee/referee_ui.h"`）
- 编译器要支持 C11（GCC、Clang、Keil 的 ARM Compiler 6 都行）。C++ 文件里可以直接包含这些头文件。

已验证：arm-none-eabi-gcc（Cortex-M7，`-Wall -Wextra` 无警告）、主机 GCC。Keil 的 AC6 基于 Clang，按下面设置即可；
**ARM Compiler 5（AC5）不支持**（没有 C11）。

#### CMake 工程（含 STM32CubeMX 生成的 CMake 工程）

在你的 `CMakeLists.txt` 里（CubeMX 工程放在 `add_subdirectory(cmake/stm32cubemx)` 之后）：

```cmake
add_subdirectory(<路径>)                                 # 库自带 CMakeLists.txt，生成目标 referee
target_link_libraries(${CMAKE_PROJECT_NAME} referee)    # 头文件路径会自动带上
```

如果你的 CMake 用 `file(GLOB_RECURSE ...)` 自动收集源码、而 `<路径>` 又在收集范围内，要把它排除掉，
否则 `tests/` 里的 `main()` 会被编进固件：

```cmake
list(FILTER <你的源文件变量> EXCLUDE REGEX "/<路径>/")
```

#### Keil MDK 工程

1. **Project → Manage → Project Items**：新建一个 Group（例如 `referee`），把 `src/` 下 3 个 .c 加进去。
2. **Options for Target → Target**：ARM Compiler 选 **Use default compiler version 6**（AC6）。
3. **Options for Target → C/C++ (AC6)**：
   - **Language C** 选 `c11` 或 `gnu11`
   - **Include Paths** 加上 `<路径>\include`（相对 `.uvprojx` 所在目录，例如 `..\User\referee\include`）
   - 要改配置（第 3 步）时，在 **Define** 里写，多个用逗号隔开，例如 `REFEREE_RX_RING_SIZE=0`

#### 其他（STM32CubeIDE、Makefile 等）

同上：把 3 个 .c 加进编译，把 `<路径>/include` 加进头文件路径，C 标准设为 C11 / gnu11。
CubeIDE：把目录拖进工程后，在 **Properties → C/C++ Build → Settings → MCU GCC Compiler → Include paths** 里加路径；
`tests/` 目录右键 **Resource Configurations → Exclude from Build**。

### 3. 配置（可选）

默认值能直接用。要改时**在编译选项里定义宏**（CMake 用下面的写法，Keil 写在 Define 里），
不要去改 `referee_conf.h`（用 submodule 时改了别人拉不到，升级时还会冲突）。

| 宏 | 默认 | 说明 |
| --- | --- | --- |
| `REFEREE_RX_RING_SIZE` | 1024 | 中断投递用的环形缓冲（字节，2 的幂）。不用 `referee_rx_push()` 时设 0 省内存 |
| `REFEREE_RX_DATA_MAX` | 300 | 能接收的最长数据段。只接常规链路时 118 就够 |
| `REFEREE_TX_DATA_MAX` | 300 | 能发送的最长数据段，不能小于 118。不发 0x0310 时 118 就够 |
| `REFEREE_DEFAULT_OFFLINE_MS` | 1000 | 多久收不到合法帧算离线（也可以在 `referee_config_t::offline_ms` 里按实例设） |

`referee_t` 一个实例的大小：默认约 2.4 KB；`RX_RING_SIZE=0` 约 1.4 KB；再把两个 `DATA_MAX` 设 118 约 1.0 KB。

```cmake
# CMake：必须 PUBLIC（宏决定 referee_t 的大小，库和你的代码要看到同一个值）
target_compile_definitions(referee PUBLIC REFEREE_RX_RING_SIZE=0)
```

**这些宏必须对整个工程生效**（库的 .c 和包含 `referee.h` 的每个文件都要看到同样的值），
否则 `referee_t` 在不同文件里大小不同，会出现莫名其妙的内存错乱。Keil 的 Target 级 Define 天然满足；
不要只给某几个文件单独设。

### 4. 接上串口和时间

库自己不碰硬件，你要给它三样东西：

| 要给的 | 怎么给 | 说明 |
| --- | --- | --- |
| 收到的字节 | `referee_rx_push()`（中断里）+ `referee_update()`（主循环 / 任务里）；或者直接 `referee_parse()` | 字节可以任意切分，不用凑整帧 |
| 发送函数 | `referee_config_t::write` 回调 | 不发东西可以不给 |
| 当前时间 (ms) | `referee_update()` / `referee_parse()` 的 `now_ms` 参数 | 任何单调递增的毫秒计数，例如 `HAL_GetTick()` |

串口参数：电源管理模块 User 口 **115200**、图传发送端 **921600**，都是 8 位数据、1 位停止、无校验、无流控。

关于 `write` 回调：返回 `true` 之后库会**马上复用**它传给你的缓冲。所以回调里要么阻塞发完（例如 `HAL_UART_Transmit`），
要么先把数据拷到你自己的发送缓冲 / 队列再启动 DMA。直接把指针交给 `HAL_UART_Transmit_DMA` 是错的，下一帧会覆盖正在发的数据。

#### 裸机（HAL，中断接收）

```c
#include "referee/referee.h"

referee_t referee;
static uint8_t rx_buf[64];

static bool referee_write(void *user, const uint8_t *data, size_t len)
{
  (void)user;
  // 阻塞发送：127 字节在 115200 下约 11 ms，偶尔发 UI / 交互可以接受；要不阻塞就自己做“拷贝 + DMA”
  return HAL_UART_Transmit(&huart6, (uint8_t *)data, (uint16_t)len, 20) == HAL_OK;
}

void referee_setup(void)   // main() 里、MX_USARTx_UART_Init() 之后调一次
{
  const referee_config_t cfg = {.write = referee_write};
  referee_init(&referee, &cfg);   // 先 init 再开接收
  HAL_UARTEx_ReceiveToIdle_IT(&huart6, rx_buf, sizeof(rx_buf));
}

// 串口空闲或缓冲收满时 HAL 回调：把收到的字节交给库，再重新开始接收
void HAL_UARTEx_RxEventCallback(UART_HandleTypeDef *huart, uint16_t size)
{
  if (huart == &huart6)
  {
    referee_rx_push(&referee, rx_buf, size);
    HAL_UARTEx_ReceiveToIdle_IT(&huart6, rx_buf, sizeof(rx_buf));
  }
}

// 溢出等错误会让 HAL 停止接收，必须重新打开，否则之后再也收不到
void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
  if (huart == &huart6)
  {
    HAL_UARTEx_ReceiveToIdle_IT(&huart6, rx_buf, sizeof(rx_buf));
  }
}

int main(void)
{
  /* HAL_Init、时钟、MX_xxx_Init …… */
  referee_setup();
  while (1)
  {
    referee_update(&referee, HAL_GetTick());   // 越勤越好；默认 1 KB 缓冲在 115200 下能撑约 80 ms
    uint16_t limit = referee_data(&referee)->robot_status.chassis_power_limit;
    /* …… 其余业务 …… */
  }
}
```

- 已经有别的东西在用这两个 HAL 回调时，把里面的内容合并进去即可（按 `huart` 区分）。
- 用 DMA 接收（921600 图传链路建议用）时写法相同，换成 `HAL_UARTEx_ReceiveToIdle_DMA`，
  并在启动后 `__HAL_DMA_DISABLE_IT(huart6.hdmarx, DMA_IT_HT)` 关掉半满中断。
  F7 / H7 有 D-Cache，DMA 缓冲要放在不经过 Cache 的 RAM，或者在回调里先 `SCB_InvalidateDCache_by_Addr`。
- **数据只在主循环里读，就不需要锁**。如果定时器中断（例如控制环）里也要读，给库配上锁，并在中断里用 `referee_read()`：

```c
static uint32_t s_primask;
static void referee_lock(void *user)   { (void)user; s_primask = __get_PRIMASK(); __disable_irq(); }
static void referee_unlock(void *user) { (void)user; __set_PRIMASK(s_primask); }
// cfg 里加上 .lock = referee_lock, .unlock = referee_unlock
```

#### FreeRTOS（或其他 RTOS）

和裸机一样在中断里 `referee_rx_push()`，只是把 `referee_update()` 放进一个专门的任务：

```c
static void referee_lock(void *user)   { (void)user; taskENTER_CRITICAL(); }
static void referee_unlock(void *user) { (void)user; taskEXIT_CRITICAL(); }

void referee_setup(void)   // 启动调度器之前调
{
  const referee_config_t cfg = {.write = referee_write, .lock = referee_lock, .unlock = referee_unlock};
  referee_init(&referee, &cfg);
  HAL_UARTEx_ReceiveToIdle_IT(&huart6, rx_buf, sizeof(rx_buf));
}

void referee_task(void *argument)
{
  for (;;)
  {
    referee_update(&referee, xTaskGetTickCount() * portTICK_PERIOD_MS);
    vTaskDelay(pdMS_TO_TICKS(2));
  }
}

// 其他任务读数据：referee_read() 在锁里拷贝，不会读到写了一半的结构体
void chassis_task(void *argument)
{
  referee_power_heat_data_t ph;
  for (;;)
  {
    if (referee_read(&referee, REFEREE_CMD_POWER_HEAT_DATA, &ph, sizeof(ph)) > 0) { /* ph.buffer_energy */ }
    /* …… */
  }
}
```

- 锁只包住一次几十到一百多字节的 `memcpy`，用临界区就行；只在任务里读的话也可以换成互斥量。
- 串口驱动已经把字节放进了自己的缓冲（例如 FreeRTOS 流缓冲区、ICBSP 的 `BspUartT`）、任务里能阻塞读的：
  不用 `referee_rx_push()`，在任务里读到多少就 `referee_parse(&referee, buf, n, now)` 多少，并设 `REFEREE_RX_RING_SIZE=0`。
- **收和发要在同一个任务里**（`referee_update` / `referee_parse` / `referee_send*` 共用内部缓冲）。
  别的任务想发 UI 或哨兵指令，就把请求放进队列，交给这个任务去发。

## 读数据与发送

读数据：

```c
// now_ms() 换成你的毫秒时间（HAL_GetTick() / xTaskGetTickCount() …）
referee_power_heat_data_t ph;
if (referee_read(&referee, REFEREE_CMD_POWER_HEAT_DATA, &ph, sizeof(ph)) > 0) { /* ph.buffer_energy … */ }
bool fresh = referee_cmd_age_ms(&referee, REFEREE_CMD_ROBOT_STATUS, now_ms()) < 300;
bool online = referee_is_online(&referee, now_ms());
```

位段字段（0x0101、0x020D、0x0120 …）用描述符取写：

```c
const referee_sentry_info_t *si = &referee_data(&referee)->sentry_info;
unsigned cost = (unsigned)REFEREE_GET(si->sentry_info, REFEREE_SENTRY_INFO_BUY_REVIVE_COST);

uint32_t cmd = 0;
cmd = (uint32_t)REFEREE_SET(cmd, REFEREE_SENTRY_CMD_CONFIRM_REVIVE, 1);
cmd = (uint32_t)REFEREE_SET(cmd, REFEREE_SENTRY_CMD_POSTURE, REFEREE_POSTURE_DEFENCE);
referee_send_sentry_cmd(&referee, cmd);   // 0x0301 / 0x0120 → 服务器 0x8080
```

UI（发给本机选手端，需要先收到 0x0201）：

```c
referee_figure_t figs[2] = {
  referee_ui_line("L0", REFEREE_FIGURE_OP_ADD, 1, REFEREE_COLOR_GREEN, 2, 960, 300, 960, 700),
  referee_ui_float("P0", REFEREE_FIGURE_OP_ADD, 1, REFEREE_COLOR_YELLOW, 20, 2, 100, 800, 12.5f),
};
referee_ui_send_figures(&referee, figs, 2);   // 自动选 0x0102
```

## 约定

- **执行上下文**：`referee_parse` / `referee_update` / `referee_send*` 必须在同一个地方调（裸机的主循环，或 RTOS 的同一个任务），
  它们共用拆帧、发送缓冲；`referee_rx_push` 可以在中断里调，但只能有一个地方投递（一个串口一个实例）。
  其他地方（别的任务、定时器中断）读数据用 `referee_read()`，并给库配上 lock / unlock。
  `on_frame` 回调在解析它的上下文里执行，回调里可以发送，但不能再调 `referee_parse`。
- **多个串口**：每个串口一个 `referee_t` 实例（例如常规链路一个、图传链路一个），互不影响。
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
