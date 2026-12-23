#ifndef WAVEFORM_H
#define WAVEFORM_H

#include <stdbool.h>
#include <stdint.h>

#define WAVE_FREQUENCY_MIN_HZ        1U
#define WAVE_FREQUENCY_MAX_HZ        1000000U
#define WAVE_DUTY_FULL_SCALE         1000U
#define WAVE_AMPLITUDE_FULL_SCALE_MV 5000U
#define WAVE_AMPLITUDE_STEP_MV       100U
#define WAVE_KEY_SAMPLE_MS           5U
#define WAVE_KEY_COUNT               7U

/* 位 0～2 对应 PA0～PA2，位 3 对应 PB1，位 4 对应 PB0，位 5 对应 PA3，位 6 对应 PB10。 */
enum
{
  WAVE_KEY_FREQ_UP        = 1U << 0,
  WAVE_KEY_FREQ_DOWN      = 1U << 1,
  WAVE_KEY_DUTY_UP        = 1U << 2,
  WAVE_KEY_DUTY_DOWN      = 1U << 3,
  WAVE_KEY_AMPLITUDE_UP   = 1U << 4,
  WAVE_KEY_AMPLITUDE_DOWN = 1U << 5,
  WAVE_KEY_TOGGLE_OUTPUT  = 1U << 6
};

typedef struct
{
  uint32_t frequency_hz;
  uint32_t duty_permille;
  uint32_t amplitude_mv;
} WaveformSettings;

typedef struct
{
  uint32_t prescaler_div;
  uint32_t period_ticks; /* ARR + 1 */
  uint32_t high_ticks;   /* 满周期代表恒高，可能为 65536。 */
} WaveformTiming;

typedef struct
{
  uint8_t pressed;
  uint8_t frequency_multiplier;
  uint8_t duty_multiplier;
} WaveformButtonEvents;

typedef struct
{
  uint32_t changed_at[WAVE_KEY_COUNT];
  uint32_t held_since[WAVE_KEY_COUNT];
  uint32_t action_at[WAVE_KEY_COUNT];
  uint8_t raw_pressed;
  uint8_t stable_pressed;
  uint8_t repeating;
  bool amplitude_pair_held;
} WaveformButtons;

WaveformButtonEvents Waveform_SampleButtons(WaveformButtons *buttons, uint32_t now, uint8_t raw_pressed);
bool Waveform_Adjust(WaveformSettings *settings, WaveformButtonEvents events);
WaveformTiming Waveform_Calculate(const WaveformSettings *settings, uint32_t timer_hz);
uint8_t Waveform_AmplitudeWiperCode(uint32_t amplitude_mv);

#endif
