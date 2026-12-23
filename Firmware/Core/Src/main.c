/**
  * @file main.c
  * @brief STM32 数字可调方波发生器
  *
  * Copyright (c) 2026 STMicroelectronics.
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  */
#include "main.h"
#include "oled.h"
#include "settings_store.h"
#include "waveform.h"

#define AMPLITUDE_UP_PIN   GPIO_PIN_0
#define DUTY_DOWN_PIN      GPIO_PIN_1
#define AMPLITUDE_DOWN_PIN GPIO_PIN_3
#define OUTPUT_TOGGLE_PIN  GPIO_PIN_10
#define POT_CS_PIN         GPIO_PIN_12
#define POT_SCK_PIN        GPIO_PIN_13
#define POT_MOSI_PIN       GPIO_PIN_15
#define POT_WRITE_WIPER    0x11U
#define SETTINGS_SAVE_MS   4000U

I2C_HandleTypeDef hi2c1;
TIM_HandleTypeDef htim1;

static WaveformSettings settings = {20000U, 500U, 3300U};
static WaveformSettings saved_settings;
static WaveformButtons buttons;
static uint32_t last_key_sample;
static uint32_t settings_changed_at;
static uint32_t timer_clock_hz;
static bool output_enabled;
static WaveformTiming pending_timing;
static bool timing_pending;

static void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_I2C1_Init(void);
static void MX_TIM1_Init(void);

static void HoldOutputLow(void)
{
  __HAL_RCC_GPIOA_CLK_ENABLE();
  HAL_GPIO_WritePin(GPIOA, GPIO_PIN_8, GPIO_PIN_RESET);
  GPIO_InitTypeDef pin = {0};
  pin.Pin = GPIO_PIN_8;
  pin.Mode = GPIO_MODE_OUTPUT_PP;
  pin.Speed = GPIO_SPEED_FREQ_HIGH;
  HAL_GPIO_Init(GPIOA, &pin);
}

static void Waveform_PublishAppliedTiming(void)
{
  if (timing_pending && (TIM1->SR & TIM_SR_UIF) != 0U)
  {
    __HAL_TIM_CLEAR_FLAG(&htim1, TIM_FLAG_UPDATE);
    timing_pending = false;
    Oled_SetTiming(&pending_timing, timer_clock_hz);
  }
}

static void Waveform_ApplyTiming(void)
{
  WaveformTiming timing = Waveform_Calculate(&settings, timer_clock_hz);
  uint32_t mode = TIM_OCMODE_PWM1;
  if (!output_enabled || timing.high_ticks == 0U)
  {
    mode = TIM_OCMODE_FORCED_INACTIVE;  /* PA8 低，SPDT 选择 GND。 */
  }
  else if (timing.high_ticks == timing.period_ticks)
  {
    mode = TIM_OCMODE_FORCED_ACTIVE;
  }

  uint32_t previous_mode = TIM1->CCMR1 & TIM_CCMR1_OC1M;
  bool continuous_pwm = mode == TIM_OCMODE_PWM1 && previous_mode == mode;
  if (continuous_pwm)
  {
    /* 在同一个自然更新事件中装入 PSC、ARR 和 CCR1。 */
    SET_BIT(TIM1->CR1, TIM_CR1_UDIS);
    Waveform_PublishAppliedTiming();
  }
  else
  {
    CLEAR_BIT(TIM1->CR1, TIM_CR1_CEN);
    if (mode != TIM_OCMODE_PWM1)
    {
      MODIFY_REG(TIM1->CCMR1, TIM_CCMR1_OC1M, mode);
    }
  }

  TIM1->PSC = timing.prescaler_div - 1U;
  TIM1->ARR = timing.period_ticks - 1U;
  /* 进入强制模式时 CCR1 可为零，满周期计数无需写入 16 位 CCR1。 */
  TIM1->CCR1 = mode == TIM_OCMODE_PWM1 ? timing.high_ticks : 0U;
  if (continuous_pwm)
  {
    __HAL_TIM_CLEAR_FLAG(&htim1, TIM_FLAG_UPDATE);
    pending_timing = timing;
    timing_pending = true;
    CLEAR_BIT(TIM1->CR1, TIM_CR1_UDIS);
    return;
  }

  TIM1->EGR = TIM_EGR_UG;
  if (mode == TIM_OCMODE_PWM1)
  {
    /* 从低电平段起步，第一次上升沿后的高电平即为完整脉宽。 */
    TIM1->CNT = timing.high_ticks;
    /* Frozen → PWM 让 OC1REF 立即按新计数和比较值计算。 */
    CLEAR_BIT(TIM1->CCMR1, TIM_CCMR1_OC1M);
    SET_BIT(TIM1->CCMR1, TIM_OCMODE_PWM1);
    SET_BIT(TIM1->CR1, TIM_CR1_CEN);
  }
  timing_pending = false;
  Oled_SetTiming(&timing, timer_clock_hz);
}

static void Waveform_ApplyAmplitude(void)
{
  uint16_t frame = (POT_WRITE_WIPER << 8) | Waveform_AmplitudeWiperCode(settings.amplitude_mv);
  /* MCP41010 SPI 模式 0，CS 低有效，先送高位。 */
  HAL_GPIO_WritePin(GPIOB, POT_CS_PIN, GPIO_PIN_RESET);
  for (uint16_t bit = 0x8000U; bit != 0U; bit >>= 1)
  {
    HAL_GPIO_WritePin(GPIOB, POT_MOSI_PIN, (frame & bit) != 0U ? GPIO_PIN_SET : GPIO_PIN_RESET);
    HAL_GPIO_WritePin(GPIOB, POT_SCK_PIN, GPIO_PIN_SET);
    HAL_GPIO_WritePin(GPIOB, POT_SCK_PIN, GPIO_PIN_RESET);
  }
  HAL_GPIO_WritePin(GPIOB, POT_CS_PIN, GPIO_PIN_SET);
  Oled_SetAmplitude(settings.amplitude_mv);
}

static void ScanButtons(uint32_t now)
{
  uint32_t port_a = GPIOA->IDR;
  uint32_t port_b = GPIOB->IDR;
  uint8_t raw_pressed = (uint8_t)(~port_a & (GPIO_PIN_0 | GPIO_PIN_1 | GPIO_PIN_2));
  if ((port_a & AMPLITUDE_DOWN_PIN) == 0U) raw_pressed |= WAVE_KEY_AMPLITUDE_DOWN;
  if ((port_b & AMPLITUDE_UP_PIN) == 0U) raw_pressed |= WAVE_KEY_AMPLITUDE_UP;
  if ((port_b & DUTY_DOWN_PIN) == 0U) raw_pressed |= WAVE_KEY_DUTY_DOWN;
  if ((port_b & OUTPUT_TOGGLE_PIN) == 0U) raw_pressed |= WAVE_KEY_TOGGLE_OUTPUT;

  WaveformButtonEvents events = Waveform_SampleButtons(&buttons, now, raw_pressed);
  WaveformSettings previous = settings;
  if (Waveform_Adjust(&settings, events))
  {
    settings_changed_at = now;
  }
  bool toggle = (events.pressed & WAVE_KEY_TOGGLE_OUTPUT) != 0U;
  if (toggle)
  {
    output_enabled = !output_enabled;
    Oled_SetOutput(output_enabled);
  }
  if (toggle || settings.frequency_hz != previous.frequency_hz ||
      settings.duty_permille != previous.duty_permille)
  {
    Waveform_ApplyTiming();
  }
  if (settings.amplitude_mv != previous.amplitude_mv)
  {
    Waveform_ApplyAmplitude();
  }
}

static void SaveSettingsWhenIdle(uint32_t now)
{
  if (now - settings_changed_at < SETTINGS_SAVE_MS ||
      (saved_settings.frequency_hz == settings.frequency_hz &&
       saved_settings.duty_permille == settings.duty_permille &&
       saved_settings.amplitude_mv == settings.amplitude_mv))
  {
    return;
  }
  /* 写入失败也按同样的时间间隔重试。 */
  settings_changed_at = now;
  if (SettingsStore_Save(&settings))
  {
    saved_settings = settings;
  }
}

int main(void)
{
  HoldOutputLow();
  HAL_Init();
  MX_GPIO_Init();
  SystemClock_Config();
  timer_clock_hz = HAL_RCC_GetPCLK2Freq(); /* APB2 = HCLK，TIM1 时钟无倍频。 */

  SettingsStore_Load(&settings);
  saved_settings = settings;
  MX_TIM1_Init();
  MX_I2C1_Init();
  Waveform_ApplyTiming();
  Waveform_ApplyAmplitude();
  Oled_SetOutput(output_enabled);

  if (HAL_TIM_PWM_Start(&htim1, TIM_CHANNEL_1) != HAL_OK)
  {
    Error_Handler();
  }
  /* HAL 使能 CH1 输出后，再把已经保持低电平的 PA8 交给 TIM1。 */
  if (!output_enabled)
  {
    CLEAR_BIT(TIM1->CR1, TIM_CR1_CEN);
  }
  HAL_TIM_MspPostInit(&htim1);

  /* 如果上电时启停键已按住，先等松开，再响应下一次按下。 */
  if (HAL_GPIO_ReadPin(GPIOB, OUTPUT_TOGGLE_PIN) == GPIO_PIN_RESET)
  {
    buttons.raw_pressed = WAVE_KEY_TOGGLE_OUTPUT;
    buttons.stable_pressed = WAVE_KEY_TOGGLE_OUTPUT;
  }

  while (1)
  {
    uint32_t now = HAL_GetTick();
    if (now - last_key_sample >= WAVE_KEY_SAMPLE_MS)
    {
      last_key_sample = now;
      ScanButtons(now);
    }
    Waveform_PublishAppliedTiming();
    SaveSettingsWhenIdle(now);
    Oled_Task(&hi2c1, HAL_GetTick());
  }
}

static void SystemClock_Config(void)
{
  RCC_OscInitTypeDef osc = {0};
  RCC_ClkInitTypeDef clocks = {0};
  osc.PLL.PLLState = RCC_PLL_ON;
  osc.OscillatorType = RCC_OSCILLATORTYPE_HSE;
  osc.HSEState = RCC_HSE_ON;
  osc.HSEPredivValue = RCC_HSE_PREDIV_DIV1;
  osc.PLL.PLLSource = RCC_PLLSOURCE_HSE;
  osc.PLL.PLLMUL = RCC_PLL_MUL9;
  if (HAL_RCC_OscConfig(&osc) != HAL_OK)
  {
    Error_Handler();
  }

  clocks.ClockType = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK |
                     RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
  clocks.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  clocks.AHBCLKDivider = RCC_SYSCLK_DIV1;
  clocks.APB1CLKDivider = RCC_HCLK_DIV2;
  clocks.APB2CLKDivider = RCC_HCLK_DIV1;
  if (HAL_RCC_ClockConfig(&clocks, FLASH_LATENCY_2) != HAL_OK)
  {
    Error_Handler();
  }
}

static void MX_I2C1_Init(void)
{
  hi2c1.Instance = I2C1;
  hi2c1.Init.ClockSpeed = 100000;
  hi2c1.Init.DutyCycle = I2C_DUTYCYCLE_2;
  hi2c1.Init.AddressingMode = I2C_ADDRESSINGMODE_7BIT;
  hi2c1.Init.DualAddressMode = I2C_DUALADDRESS_DISABLE;
  hi2c1.Init.GeneralCallMode = I2C_GENERALCALL_DISABLE;
  hi2c1.Init.NoStretchMode = I2C_NOSTRETCH_DISABLE;
  if (HAL_I2C_Init(&hi2c1) != HAL_OK)
  {
    Error_Handler();
  }
}

static void MX_TIM1_Init(void)
{
  TIM_OC_InitTypeDef channel = {0};
  htim1.Instance = TIM1;
  htim1.Init.CounterMode = TIM_COUNTERMODE_UP;
  htim1.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
  htim1.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_ENABLE;
  /* Base_Init 调用现有 MSP 时钟初始化。 */
  if (HAL_TIM_Base_Init(&htim1) != HAL_OK || HAL_TIM_PWM_Init(&htim1) != HAL_OK)
  {
    Error_Handler();
  }
  channel.OCMode = TIM_OCMODE_PWM1;
  channel.OCPolarity = TIM_OCPOLARITY_HIGH;
  channel.OCNPolarity = TIM_OCNPOLARITY_HIGH;
  channel.OCFastMode = TIM_OCFAST_DISABLE;
  channel.OCIdleState = TIM_OCIDLESTATE_RESET;
  channel.OCNIdleState = TIM_OCNIDLESTATE_RESET;
  if (HAL_TIM_PWM_ConfigChannel(&htim1, &channel, TIM_CHANNEL_1) != HAL_OK)
  {
    Error_Handler();
  }
  /* UG 装载预装值，UIF 只用于记录自然周期边界。 */
  SET_BIT(TIM1->CR1, TIM_CR1_URS);
  __HAL_TIM_CLEAR_FLAG(&htim1, TIM_FLAG_UPDATE);
}

static void MX_GPIO_Init(void)
{
  GPIO_InitTypeDef pins = {0};
  pins.Pin = GPIO_PIN_0 | GPIO_PIN_1 | GPIO_PIN_2 | AMPLITUDE_DOWN_PIN;
  pins.Mode = GPIO_MODE_INPUT;
  pins.Pull = GPIO_PULLUP;
  HAL_GPIO_Init(GPIOA, &pins);

  __HAL_RCC_GPIOB_CLK_ENABLE();
  pins.Pin = AMPLITUDE_UP_PIN | DUTY_DOWN_PIN | OUTPUT_TOGGLE_PIN;
  HAL_GPIO_Init(GPIOB, &pins);

  /* 推挽 3.3 V SPI，对 5 V MCP41010 使用外部电平转换。 */
  HAL_GPIO_WritePin(GPIOB, POT_CS_PIN, GPIO_PIN_SET);
  HAL_GPIO_WritePin(GPIOB, POT_SCK_PIN | POT_MOSI_PIN, GPIO_PIN_RESET);
  pins.Pin = POT_CS_PIN | POT_SCK_PIN | POT_MOSI_PIN;
  pins.Mode = GPIO_MODE_OUTPUT_PP;
  pins.Pull = GPIO_NOPULL;
  pins.Speed = GPIO_SPEED_FREQ_MEDIUM;
  HAL_GPIO_Init(GPIOB, &pins);
}

void Error_Handler(void)
{
  HoldOutputLow();
  __disable_irq();
  while (1)
  {
  }
}

#ifdef USE_FULL_ASSERT
void assert_failed(uint8_t *file, uint32_t line)
{
  (void)file;
  (void)line;
  Error_Handler();
}
#endif
