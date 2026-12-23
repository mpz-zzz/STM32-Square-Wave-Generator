#ifndef OLED_H
#define OLED_H

#include "stm32f1xx_hal.h"
#include "waveform.h"

/* 默认使用 128x64 SSD1306。确认实物为 SH1106 时可在编译选项设为 1。 */
#ifndef WAVE_OLED_SH1106
#define WAVE_OLED_SH1106 0
#endif

/* 根据已量化的定时器计数生成频率、周期和占空比三个文本行。 */
void Oled_SetTiming(const WaveformTiming *timing, uint32_t timer_hz);
/* 显示幅值设定，单位 mV。 */
void Oled_SetAmplitude(uint32_t amplitude_mv);
void Oled_SetOutput(bool enabled);
/* 供主循环反复调用，按当前毫秒时间推进初始化和分段刷新。 */
void Oled_Task(I2C_HandleTypeDef *bus, uint32_t now);

#endif
