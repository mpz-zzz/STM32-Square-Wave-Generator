#include "oled.h"

#include <string.h>

/* 128x64 屏幕按每 8 行一页组织，每页 128 字节。一次提交 16 列，便于穿插按键扫描。 */
#define OLED_WIDTH           128U
#define OLED_PAGES           8U
#define OLED_CHUNK_SIZE      16U
#define OLED_TIMEOUT_MS      5U
#define OLED_POWER_UP_MS     100U
#define OLED_RETRY_MS        1000U
/* I2C 控制字节的 D/C 位决定后续字节是控制器命令还是显存数据。 */
#define OLED_COMMAND         0x00U
#define OLED_DATA            0x40U
#define FONT_WIDTH           6U

#if WAVE_OLED_SH1106
/* 此处选用 SH1106 模块的 2 列偏移，将 128 个显示列对准控制器的显存。 */
#define OLED_COLUMN_OFFSET   2U
#else
#define OLED_COLUMN_OFFSET   0U
#endif

enum { STATUS_PAGE = 0, FREQUENCY_PAGE = 2, PERIOD_PAGE = 3, DUTY_PAGE = 5, AMPLITUDE_PAGE = 7 };

/* 6x8 字模取自课设资料中的 afiskon/stm32-ssd1306，并转为 OLED 按列存储的格式。
 * MIT License
 * Copyright (c) 2018 Aleksander Alekseev
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */
static const uint8_t glyphs[][FONT_WIDTH] = {
  {0x00, 0x00, 0x00, 0x00, 0x00, 0x00}, /* ASCII 32 */
  {0x00, 0x00, 0x5F, 0x00, 0x00, 0x00}, /* ASCII 33 */
  {0x00, 0x07, 0x00, 0x07, 0x00, 0x00}, /* ASCII 34 */
  {0x14, 0x7F, 0x14, 0x7F, 0x14, 0x00}, /* ASCII 35 */
  {0x24, 0x2A, 0x7F, 0x2A, 0x12, 0x00}, /* ASCII 36 */
  {0x23, 0x13, 0x08, 0x64, 0x62, 0x00}, /* ASCII 37 */
  {0x36, 0x49, 0x56, 0x20, 0x50, 0x00}, /* ASCII 38 */
  {0x00, 0x08, 0x07, 0x03, 0x00, 0x00}, /* ASCII 39 */
  {0x00, 0x1C, 0x22, 0x41, 0x00, 0x00}, /* ASCII 40 */
  {0x00, 0x41, 0x22, 0x1C, 0x00, 0x00}, /* ASCII 41 */
  {0x2A, 0x1C, 0x7F, 0x1C, 0x2A, 0x00}, /* ASCII 42 */
  {0x08, 0x08, 0x3E, 0x08, 0x08, 0x00}, /* ASCII 43 */
  {0x00, 0x00, 0x70, 0x30, 0x00, 0x00}, /* ASCII 44 */
  {0x08, 0x08, 0x08, 0x08, 0x08, 0x00}, /* ASCII 45 */
  {0x00, 0x00, 0x60, 0x60, 0x00, 0x00}, /* ASCII 46 */
  {0x20, 0x10, 0x08, 0x04, 0x02, 0x00}, /* ASCII 47 */
  {0x3E, 0x51, 0x49, 0x45, 0x3E, 0x00}, /* ASCII 48 */
  {0x00, 0x42, 0x7F, 0x40, 0x00, 0x00}, /* ASCII 49 */
  {0x72, 0x49, 0x49, 0x49, 0x46, 0x00}, /* ASCII 50 */
  {0x21, 0x41, 0x49, 0x4D, 0x33, 0x00}, /* ASCII 51 */
  {0x18, 0x14, 0x12, 0x7F, 0x10, 0x00}, /* ASCII 52 */
  {0x27, 0x45, 0x45, 0x45, 0x39, 0x00}, /* ASCII 53 */
  {0x3C, 0x4A, 0x49, 0x49, 0x31, 0x00}, /* ASCII 54 */
  {0x41, 0x21, 0x11, 0x09, 0x07, 0x00}, /* ASCII 55 */
  {0x36, 0x49, 0x49, 0x49, 0x36, 0x00}, /* ASCII 56 */
  {0x46, 0x49, 0x49, 0x29, 0x1E, 0x00}, /* ASCII 57 */
  {0x00, 0x00, 0x14, 0x00, 0x00, 0x00}, /* ASCII 58 */
  {0x00, 0x40, 0x34, 0x00, 0x00, 0x00}, /* ASCII 59 */
  {0x00, 0x08, 0x14, 0x22, 0x41, 0x00}, /* ASCII 60 */
  {0x14, 0x14, 0x14, 0x14, 0x14, 0x00}, /* ASCII 61 */
  {0x00, 0x41, 0x22, 0x14, 0x08, 0x00}, /* ASCII 62 */
  {0x02, 0x01, 0x59, 0x09, 0x06, 0x00}, /* ASCII 63 */
  {0x3E, 0x41, 0x5D, 0x59, 0x4E, 0x00}, /* ASCII 64 */
  {0x7C, 0x12, 0x11, 0x12, 0x7C, 0x00}, /* ASCII 65 */
  {0x7F, 0x49, 0x49, 0x49, 0x36, 0x00}, /* ASCII 66 */
  {0x3E, 0x41, 0x41, 0x41, 0x22, 0x00}, /* ASCII 67 */
  {0x7F, 0x41, 0x41, 0x41, 0x3E, 0x00}, /* ASCII 68 */
  {0x7F, 0x49, 0x49, 0x49, 0x41, 0x00}, /* ASCII 69 */
  {0x7F, 0x09, 0x09, 0x09, 0x01, 0x00}, /* ASCII 70 */
  {0x3E, 0x41, 0x41, 0x51, 0x73, 0x00}, /* ASCII 71 */
  {0x7F, 0x08, 0x08, 0x08, 0x7F, 0x00}, /* ASCII 72 */
  {0x00, 0x41, 0x7F, 0x41, 0x00, 0x00}, /* ASCII 73 */
  {0x20, 0x40, 0x41, 0x3F, 0x01, 0x00}, /* ASCII 74 */
  {0x7F, 0x08, 0x14, 0x22, 0x41, 0x00}, /* ASCII 75 */
  {0x7F, 0x40, 0x40, 0x40, 0x40, 0x00}, /* ASCII 76 */
  {0x7F, 0x02, 0x1C, 0x02, 0x7F, 0x00}, /* ASCII 77 */
  {0x7F, 0x04, 0x08, 0x10, 0x7F, 0x00}, /* ASCII 78 */
  {0x3E, 0x41, 0x41, 0x41, 0x3E, 0x00}, /* ASCII 79 */
  {0x7F, 0x09, 0x09, 0x09, 0x06, 0x00}, /* ASCII 80 */
  {0x3E, 0x41, 0x51, 0x21, 0x5E, 0x00}, /* ASCII 81 */
  {0x7F, 0x09, 0x19, 0x29, 0x46, 0x00}, /* ASCII 82 */
  {0x26, 0x49, 0x49, 0x49, 0x32, 0x00}, /* ASCII 83 */
  {0x03, 0x01, 0x7F, 0x01, 0x03, 0x00}, /* ASCII 84 */
  {0x3F, 0x40, 0x40, 0x40, 0x3F, 0x00}, /* ASCII 85 */
  {0x1F, 0x20, 0x40, 0x20, 0x1F, 0x00}, /* ASCII 86 */
  {0x3F, 0x40, 0x38, 0x40, 0x3F, 0x00}, /* ASCII 87 */
  {0x63, 0x14, 0x08, 0x14, 0x63, 0x00}, /* ASCII 88 */
  {0x03, 0x04, 0x78, 0x04, 0x03, 0x00}, /* ASCII 89 */
  {0x61, 0x59, 0x49, 0x4D, 0x43, 0x00}, /* ASCII 90 */
  {0x00, 0x7F, 0x41, 0x41, 0x41, 0x00}, /* ASCII 91 */
  {0x02, 0x04, 0x08, 0x10, 0x20, 0x00}, /* ASCII 92 */
  {0x00, 0x41, 0x41, 0x41, 0x7F, 0x00}, /* ASCII 93 */
  {0x04, 0x02, 0x01, 0x02, 0x04, 0x00}, /* ASCII 94 */
  {0x40, 0x40, 0x40, 0x40, 0x40, 0x00}, /* ASCII 95 */
  {0x00, 0x03, 0x07, 0x08, 0x00, 0x00}, /* ASCII 96 */
  {0x20, 0x54, 0x54, 0x78, 0x40, 0x00}, /* ASCII 97 */
  {0x7F, 0x28, 0x44, 0x44, 0x38, 0x00}, /* ASCII 98 */
  {0x38, 0x44, 0x44, 0x44, 0x28, 0x00}, /* ASCII 99 */
  {0x38, 0x44, 0x44, 0x28, 0x7F, 0x00}, /* ASCII 100 */
  {0x38, 0x54, 0x54, 0x54, 0x18, 0x00}, /* ASCII 101 */
  {0x00, 0x08, 0x7E, 0x09, 0x02, 0x00}, /* ASCII 102 */
  {0x18, 0x24, 0x24, 0x1C, 0x78, 0x00}, /* ASCII 103 */
  {0x7F, 0x08, 0x04, 0x04, 0x78, 0x00}, /* ASCII 104 */
  {0x00, 0x44, 0x7D, 0x40, 0x00, 0x00}, /* ASCII 105 */
  {0x20, 0x40, 0x40, 0x3D, 0x00, 0x00}, /* ASCII 106 */
  {0x7F, 0x10, 0x28, 0x44, 0x00, 0x00}, /* ASCII 107 */
  {0x00, 0x41, 0x7F, 0x40, 0x00, 0x00}, /* ASCII 108 */
  {0x7C, 0x04, 0x78, 0x04, 0x78, 0x00}, /* ASCII 109 */
  {0x7C, 0x08, 0x04, 0x04, 0x78, 0x00}, /* ASCII 110 */
  {0x38, 0x44, 0x44, 0x44, 0x38, 0x00}, /* ASCII 111 */
  {0x7C, 0x18, 0x24, 0x24, 0x18, 0x00}, /* ASCII 112 */
  {0x18, 0x24, 0x24, 0x18, 0x7C, 0x00}, /* ASCII 113 */
  {0x7C, 0x08, 0x04, 0x04, 0x08, 0x00}, /* ASCII 114 */
  {0x48, 0x54, 0x54, 0x54, 0x24, 0x00}, /* ASCII 115 */
  {0x04, 0x04, 0x3F, 0x44, 0x24, 0x00}, /* ASCII 116 */
  {0x3C, 0x40, 0x40, 0x20, 0x7C, 0x00}, /* ASCII 117 */
  {0x1C, 0x20, 0x40, 0x20, 0x1C, 0x00}, /* ASCII 118 */
  {0x3C, 0x40, 0x30, 0x40, 0x3C, 0x00}, /* ASCII 119 */
  {0x44, 0x28, 0x10, 0x28, 0x44, 0x00}, /* ASCII 120 */
  {0x4C, 0x10, 0x10, 0x10, 0x7C, 0x00}, /* ASCII 121 */
  {0x44, 0x64, 0x54, 0x4C, 0x44, 0x00}, /* ASCII 122 */
  {0x00, 0x08, 0x36, 0x41, 0x00, 0x00}, /* ASCII 123 */
  {0x00, 0x00, 0x77, 0x00, 0x00, 0x00}, /* ASCII 124 */
  {0x00, 0x41, 0x36, 0x08, 0x00, 0x00}, /* ASCII 125 */
  {0x02, 0x01, 0x02, 0x04, 0x02, 0x00}, /* ASCII 126 */
};

static uint8_t framebuffer[OLED_PAGES][OLED_WIDTH]; /* 主控内存中的画面，1 字节表示一列 8 个像素。 */
static uint8_t dirty_pages;     /* 位 n 为 1 时，第 n 页还有数据待发送。 */
static uint8_t transfer_buffer[OLED_WIDTH];
static uint8_t transfer_page;
static uint8_t transfer_column; /* 当前待刷新页内的下一个列位置。 */
static uint16_t address;        /* 保存左移一位的 7 位地址，0 表示等待初始化或重试。 */
static bool display_on;         /* 控制器点亮命令是否已经发送成功。 */
static uint32_t offline_since;  /* 上次进入等待状态的毫秒时刻，上电初值为 0。 */
/* 第一次探测前等待模块上电稳定。运行中如果通信失败，则改为 OLED_RETRY_MS 后重试。 */
static uint32_t retry_delay_ms = OLED_POWER_UP_MS;

/* 将一行文本写入指定页的缓冲区，并标记该页待发送。 */
static void DrawLine(uint8_t page, const char *text)
{
  uint8_t row[OLED_WIDTH] = {0};
  for (uint32_t column = 0; *text && column + FONT_WIDTH <= OLED_WIDTH; column += FONT_WIDTH)
  {
    unsigned char character = (unsigned char)*text++;
    if (character >= ' ' && character <= '~')
    {
      memcpy(&row[column], glyphs[character - ' '], FONT_WIDTH);
    }
  }
  if (memcmp(framebuffer[page], row, sizeof(row)) != 0)
  {
    memcpy(framebuffer[page], row, sizeof(row));
    dirty_pages |= 1U << page;
  }
}

/* 把无符号整数追加到 out，返回下一字符位置，由调用者继续写单位或字符串结束符。 */
static char *AppendUnsigned(char *out, uint32_t value)
{
  /* uint32_t 最多 10 位。先用取余法从低位到高位收集数字，0 也要写出一位。 */
  char digits[10];
  uint32_t used = 0;
  do
  {
    digits[used++] = (char)('0' + value % 10U);
    value /= 10U;
  } while (value != 0U);

  /* 倒序取出，实际显示按高位到低位排列。 */
  do
  {
    *out++ = digits[--used];
  } while (used != 0U);
  return out;
}

static void DrawValue(uint8_t page, const char *label, uint32_t value, uint32_t scale, const char *unit)
{
  char line[22];
  strcpy(line, label);
  char *end = AppendUnsigned(line + strlen(label), value / scale);
  *end++ = '.';
  for (uint32_t place = scale / 10U; place != 0U; place /= 10U)
  {
    *end++ = (char)('0' + (value / place) % 10U);
  }
  strcpy(end, unit);
  DrawLine(page, line);
}

void Oled_SetTiming(const WaveformTiming *timing, uint32_t timer_hz)
{
  uint32_t cycle = timing->prescaler_div * timing->period_ticks;
  uint32_t freq_millihz = (uint32_t)(((uint64_t)timer_hz * 1000U + cycle / 2U) / cycle);
  uint32_t period_ns = (uint32_t)(((uint64_t)cycle * 1000000000U + timer_hz / 2U) / timer_hz);
  uint32_t duty = (timing->high_ticks * WAVE_DUTY_FULL_SCALE + timing->period_ticks / 2U) /
                  timing->period_ticks;

  if (freq_millihz >= 1000000U)
  {
    DrawValue(FREQUENCY_PAGE, "FREQ ", (freq_millihz + 500U) / 1000U, 1000U, " kHz");
  }
  else
  {
    DrawValue(FREQUENCY_PAGE, "FREQ ", freq_millihz, 1000U, " Hz");
  }

  if (period_ns >= 1000000000U)
  {
    DrawValue(PERIOD_PAGE, "T    ", (period_ns + 500000U) / 1000000U, 1000U, " s");
  }
  else if (period_ns >= 1000000U)
  {
    DrawValue(PERIOD_PAGE, "T    ", (period_ns + 500U) / 1000U, 1000U, " ms");
  }
  else
  {
    DrawValue(PERIOD_PAGE, "T    ", period_ns, 1000U, " us");
  }
  DrawValue(DUTY_PAGE, "DUTY ", duty, 10U, " %");
}

void Oled_SetAmplitude(uint32_t amplitude_mv)
{
  DrawValue(AMPLITUDE_PAGE, "AMP  ", amplitude_mv / 100U, 10U, " V");
}

void Oled_SetOutput(bool enabled)
{
  DrawLine(STATUS_PAGE, enabled ? "SQUARE WAVE [ON]" : "SQUARE WAVE [OFF]");
}

/* 在硬件总线上探测一次候选地址。HAL_OK 表示 OLED 对该地址有应答。 */
static HAL_StatusTypeDef Probe(I2C_HandleTypeDef *bus, uint16_t candidate)
{
  return HAL_I2C_IsDeviceReady(bus, candidate, 1, OLED_TIMEOUT_MS);
}

/* 复用 HAL 的 Mem_Write，让 8 位子地址位置发送 OLED 控制字节，随后发送数据。 */
static HAL_StatusTypeDef Write(I2C_HandleTypeDef *bus, uint8_t control, uint8_t *bytes, uint16_t count)
{
  return HAL_I2C_Mem_Write(bus, address, control, I2C_MEMADD_SIZE_8BIT, bytes, count, OLED_TIMEOUT_MS);
}

/* 记录硬件 I2C 失败的时间，暂时跳过 OLED，约 1 s 后重新探测、初始化并重刷画面。 */
static void ScheduleRetry(uint32_t now)
{
  address = 0;
  display_on = false;
  offline_since = now;
  retry_delay_ms = OLED_RETRY_MS;
}

/* 配置 OLED 控制器。先让屏幕保持关闭，等整屏显存同步完成后再发送点亮命令。 */
static void StartDisplay(I2C_HandleTypeDef *bus, uint32_t now)
{
  uint8_t commands[] = {
    0xAE,               /* 关闭显示，待显存写完再点亮 */
    0xD5, 0x80,         /* 显示时钟 */
    0xA8, 0x3F,         /* 64 行扫描 */
    0xD3, 0x00, 0x40,   /* 行偏移 0，起始行为 0 */
#if WAVE_OLED_SH1106
    0xAD, 0x8B,         /* SH1106 内部 DC-DC */
#else
    0x8D, 0x14,         /* SSD1306 内部电荷泵 */
    0x20, 0x02,         /* SSD1306 页寻址模式 */
#endif
    0xA1, 0xC8,         /* 段和 COM 扫描方向 */
    0xDA, 0x12,         /* COM 引脚配置 */
    0x81, 0x7F,         /* 对比度 */
    0xD9, 0x22,         /* 预充电周期 */
    0xA4, 0xA6,         /* 跟随显存，正常极性 */
  };

  /* 实物依次探测两种常见地址。HAL 的 DevAddress 参数要求将 7 位地址左移一位。 */
  static const uint16_t addresses[] = {0x3CU << 1, 0x3DU << 1};
  for (uint32_t i = 0; i < sizeof(addresses) / sizeof(addresses[0]); ++i)
  {
    if (Probe(bus, addresses[i]) == HAL_OK)
    {
      address = addresses[i];
      if (Write(bus, OLED_COMMAND, commands, sizeof(commands)) == HAL_OK)
      {
        /* 初始化命令发送成功，从第 0 列开始同步整屏。 */
        transfer_column = 0;
        dirty_pages = (1U << OLED_PAGES) - 1U;
        return;
      }
      break;
    }
  }
  /* 两个地址均无应答，或初始化命令发送失败，主循环继续运行并稍后重试。 */
  ScheduleRetry(now);
}

/**
  * @brief 在主循环中推进 OLED 状态。依次处理上电等待、初始化、写显存和点亮屏幕。
  * @param bus 硬件 I2C1 句柄。软件 I2C 时序由 PB6/PB7 直接产生。
  * @param now 当前 HAL 毫秒计数，用于上电等待和重试间隔。
  */
void Oled_Task(I2C_HandleTypeDef *bus, uint32_t now)
{
  /* 上电或失败后尚在等待期，或者屏幕已点亮且没有新内容时，本轮直接返回。 */
  if ((address == 0U && now - offline_since < retry_delay_ms) ||
      (display_on && dirty_pages == 0U && transfer_column == 0U))
  {
    return;
  }
  /* 总线忙时等下一轮，避免进入 HAL 默认的 BUSY 等待。 */
  if (__HAL_I2C_GET_FLAG(bus, I2C_FLAG_BUSY))
  {
    return;
  }
  if (address == 0U)
  {
    /* 等待期结束，尝试初始化。显存发送留给后续循环。 */
    StartDisplay(bus, now);
    return;
  }
  if (dirty_pages == 0U && transfer_column == 0U)
  {
    /* 上面的空闲判断已排除点亮状态，此时表示首次整屏同步完成，可以点亮。 */
    uint8_t command = 0xAF;
    display_on = Write(bus, OLED_COMMAND, &command, 1) == HAL_OK;
    if (!display_on)
    {
      ScheduleRetry(now);
    }
    return;
  }

  if (transfer_column == 0U)
  {
    /* 轮询各页，使用单页快照完成分段刷新。 */
    while ((dirty_pages & (1U << transfer_page)) == 0U)
    {
      transfer_page = (transfer_page + 1U) % OLED_PAGES;
    }
    memcpy(transfer_buffer, framebuffer[transfer_page], sizeof(transfer_buffer));
    dirty_pages &= ~(1U << transfer_page);
  }

  uint8_t column = transfer_column + OLED_COLUMN_OFFSET;
  uint8_t position[] = {0xB0U | transfer_page, column & 0x0FU, 0x10U | (column >> 4)};
  if (Write(bus, OLED_COMMAND, position, sizeof(position)) != HAL_OK ||
      Write(bus, OLED_DATA, &transfer_buffer[transfer_column], OLED_CHUNK_SIZE) != HAL_OK)
  {
    ScheduleRetry(now);
    return;
  }
  transfer_column += OLED_CHUNK_SIZE;
  if (transfer_column == OLED_WIDTH)
  {
    transfer_page = (transfer_page + 1U) % OLED_PAGES;
    transfer_column = 0U;
  }
}
