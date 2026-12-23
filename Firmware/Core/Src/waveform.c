#include "waveform.h"

#define BUTTON_DEBOUNCE_MS    20U
#define BUTTON_HOLD_MS       500U
#define BUTTON_FAST_MS      1500U
#define BUTTON_FASTEST_MS   3000U
#define TIMER_MAX_TICKS    65536U

#define FREQ_KEYS (WAVE_KEY_FREQ_UP | WAVE_KEY_FREQ_DOWN)
#define DUTY_KEYS (WAVE_KEY_DUTY_UP | WAVE_KEY_DUTY_DOWN)
#define AMP_KEYS  (WAVE_KEY_AMPLITUDE_UP | WAVE_KEY_AMPLITUDE_DOWN)

static uint8_t RepeatMultiplier(uint32_t held_ms, uint8_t max_multiplier)
{
  if (held_ms >= BUTTON_FASTEST_MS) return max_multiplier;
  if (held_ms >= BUTTON_FAST_MS) return 5U;
  return 1U;
}

WaveformButtonEvents Waveform_SampleButtons(WaveformButtons *buttons, uint32_t now, uint8_t raw_pressed)
{
  WaveformButtonEvents events = {0, 1, 1};

  for (uint32_t i = 0; i < WAVE_KEY_COUNT; ++i)
  {
    uint8_t bit = 1U << i;
    if ((raw_pressed ^ buttons->raw_pressed) & bit)
    {
      buttons->changed_at[i] = now;
    }
    else if ((raw_pressed ^ buttons->stable_pressed) & bit)
    {
      if (now - buttons->changed_at[i] < BUTTON_DEBOUNCE_MS)
      {
        continue;
      }

      buttons->stable_pressed ^= bit;
      if ((raw_pressed & bit) != 0U)
      {
        buttons->held_since[i] = now;
        buttons->action_at[i] = now;
        if ((bit & AMP_KEYS) == 0U)
        {
          events.pressed |= bit;
        }
      }
      /* 幅值短按在松开时调一步。 */
      else if ((buttons->repeating & bit) == 0U)
      {
        events.pressed |= bit & AMP_KEYS;
      }
      buttons->repeating &= (uint8_t)~bit;
    }
    else if ((raw_pressed & bit) != 0U && bit != WAVE_KEY_TOGGLE_OUTPUT)
    {
      uint32_t held_ms = now - buttons->held_since[i];
      uint32_t repeat_ms = held_ms >= BUTTON_FASTEST_MS ? 25U :
                           held_ms >= BUTTON_FAST_MS ? 60U : 100U;
      if (held_ms >= BUTTON_HOLD_MS &&
          ((buttons->repeating & bit) == 0U || now - buttons->action_at[i] >= repeat_ms))
      {
        buttons->action_at[i] = now;
        buttons->repeating |= bit;
        events.pressed |= bit;
        if ((bit & FREQ_KEYS) != 0U)
        {
          events.frequency_multiplier = RepeatMultiplier(held_ms, 20U);
        }
        else if ((bit & DUTY_KEYS) != 0U)
        {
          events.duty_multiplier = RepeatMultiplier(held_ms, 10U);
        }
      }
    }
  }
  buttons->raw_pressed = raw_pressed;

  if ((raw_pressed & FREQ_KEYS) == FREQ_KEYS) events.pressed &= (uint8_t)~FREQ_KEYS;
  if ((raw_pressed & DUTY_KEYS) == DUTY_KEYS) events.pressed &= (uint8_t)~DUTY_KEYS;

  uint8_t stable_amp = buttons->stable_pressed & AMP_KEYS;
  if (stable_amp == AMP_KEYS)
  {
    buttons->amplitude_pair_held = true;
  }
  /* 两个幅值键冲突时屏蔽调节，直至两键都松开。 */
  if (buttons->amplitude_pair_held || (raw_pressed & AMP_KEYS) == AMP_KEYS)
  {
    events.pressed &= (uint8_t)~AMP_KEYS;
    if (((raw_pressed | stable_amp) & AMP_KEYS) == 0U)
    {
      buttons->amplitude_pair_held = false;
    }
  }
  return events;
}

static uint32_t FrequencyStep(uint32_t frequency_hz)
{
  uint32_t step = 1U;
  while (frequency_hz >= 1000U)
  {
    frequency_hz /= 10U;
    step *= 10U;
  }
  return step;
}

static uint32_t AdjustFrequency(uint32_t frequency_hz, WaveformButtonEvents events)
{
  switch (events.pressed & FREQ_KEYS)
  {
    case WAVE_KEY_FREQ_UP:
    {
      uint32_t step = FrequencyStep(frequency_hz);
      uint32_t next = (frequency_hz / step + events.frequency_multiplier) * step;
      return next < WAVE_FREQUENCY_MAX_HZ ? next : WAVE_FREQUENCY_MAX_HZ;
    }
    case WAVE_KEY_FREQ_DOWN:
    {
      uint32_t step = FrequencyStep(frequency_hz - 1U);
      uint32_t units = (frequency_hz - 1U) / step + 1U;
      return units > events.frequency_multiplier ?
             (units - events.frequency_multiplier) * step : WAVE_FREQUENCY_MIN_HZ;
    }
    default:
      return frequency_hz;
  }
}

bool Waveform_Adjust(WaveformSettings *settings, WaveformButtonEvents events)
{
  uint32_t frequency = AdjustFrequency(settings->frequency_hz, events);
  uint32_t duty = settings->duty_permille;
  uint32_t amplitude = settings->amplitude_mv;

  uint32_t duty_step = events.duty_multiplier > 0U ? events.duty_multiplier : 1U;
  switch (events.pressed & DUTY_KEYS)
  {
    case WAVE_KEY_DUTY_UP:
      if (duty < WAVE_DUTY_FULL_SCALE)
      {
        uint32_t next = (duty / duty_step + 1U) * duty_step;
        duty = next < WAVE_DUTY_FULL_SCALE ? next : WAVE_DUTY_FULL_SCALE;
      }
      break;
    case WAVE_KEY_DUTY_DOWN:
      if (duty > 0U)
      {
        duty = ((duty - 1U) / duty_step) * duty_step;
      }
      break;
  }
  switch (events.pressed & AMP_KEYS)
  {
    case WAVE_KEY_AMPLITUDE_UP:
      if (amplitude < WAVE_AMPLITUDE_FULL_SCALE_MV) amplitude += WAVE_AMPLITUDE_STEP_MV;
      break;
    case WAVE_KEY_AMPLITUDE_DOWN:
      if (amplitude > 0U) amplitude -= WAVE_AMPLITUDE_STEP_MV;
      break;
  }

  bool changed = frequency != settings->frequency_hz || duty != settings->duty_permille ||
                 amplitude != settings->amplitude_mv;
  *settings = (WaveformSettings){frequency, duty, amplitude};
  return changed;
}

WaveformTiming Waveform_Calculate(const WaveformSettings *settings, uint32_t timer_hz)
{
  /* 最小预分频，使四舍五入后的 ARR + 1 可以装入定时器。 */
  uint32_t divider = (2U * timer_hz / settings->frequency_hz) / (2U * TIMER_MAX_TICKS + 1U) + 1U;
  uint32_t rate = divider * settings->frequency_hz;
  uint32_t ticks = (timer_hz + rate / 2U) / rate;
  uint32_t high = (ticks * settings->duty_permille + WAVE_DUTY_FULL_SCALE / 2U) /
                  WAVE_DUTY_FULL_SCALE;
  return (WaveformTiming){divider, ticks, high};
}

uint8_t Waveform_AmplitudeWiperCode(uint32_t amplitude_mv)
{
  /* MCP41010 的理想分压比为 code / 256，最大码为 255。 */
  uint32_t code = (amplitude_mv * 256U + WAVE_AMPLITUDE_FULL_SCALE_MV / 2U) /
                  WAVE_AMPLITUDE_FULL_SCALE_MV;
  return code > UINT8_MAX ? UINT8_MAX : (uint8_t)code;
}
