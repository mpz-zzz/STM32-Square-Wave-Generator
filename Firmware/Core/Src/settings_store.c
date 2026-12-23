#include "settings_store.h"

#include "stm32f1xx_hal.h"

/* STM32F103C8T6 64 KiB Flash 的末两页，由 Keil 和 GNU 链接配置预留。 */
#define SETTINGS_PAGE_0 0x0800F800U
#define SETTINGS_PAGE_1 (SETTINGS_PAGE_0 + FLASH_PAGE_SIZE)
#define SETTINGS_END    (SETTINGS_PAGE_1 + FLASH_PAGE_SIZE)
#define SETTINGS_MAGIC  0x53473031U

enum { RECORD_MAGIC, RECORD_SEQUENCE, RECORD_FREQ, RECORD_DUTY, RECORD_AMP, RECORD_CRC, RECORD_WORD_COUNT };
#define RECORD_SIZE (RECORD_WORD_COUNT * sizeof(uint32_t))

static uint32_t latest_address;
static uint32_t latest_sequence;

static uint32_t RecordCrc(const uint32_t *words)
{
  uint32_t crc = UINT32_MAX;
  /* IEEE CRC-32，按 STM32 的小端字节顺序。 */
  for (uint32_t i = 0; i < RECORD_CRC; ++i)
  {
    crc ^= words[i];
    for (uint32_t bit = 0; bit < 32U; ++bit)
    {
      crc = (crc >> 1) ^ ((crc & 1U) != 0U ? 0xEDB88320U : 0U);
    }
  }
  return ~crc;
}

static bool ReadRecord(uint32_t address, uint32_t *words)
{
  const volatile uint32_t *flash = (const volatile uint32_t *)(uintptr_t)address;
  if (flash[RECORD_MAGIC] != SETTINGS_MAGIC)
  {
    return false;
  }
  for (uint32_t i = 0; i < RECORD_WORD_COUNT; ++i)
  {
    words[i] = flash[i];
  }
  return words[RECORD_CRC] == RecordCrc(words) &&
         words[RECORD_FREQ] >= WAVE_FREQUENCY_MIN_HZ &&
         words[RECORD_FREQ] <= WAVE_FREQUENCY_MAX_HZ &&
         words[RECORD_DUTY] <= WAVE_DUTY_FULL_SCALE &&
         words[RECORD_AMP] <= WAVE_AMPLITUDE_FULL_SCALE_MV &&
         words[RECORD_AMP] % WAVE_AMPLITUDE_STEP_MV == 0U;
}

void SettingsStore_Load(WaveformSettings *settings)
{
  latest_address = 0U;
  latest_sequence = 0U;
  for (uint32_t page = SETTINGS_PAGE_0; page < SETTINGS_END; page += FLASH_PAGE_SIZE)
  {
    for (uint32_t address = page; address + RECORD_SIZE <= page + FLASH_PAGE_SIZE; address += RECORD_SIZE)
    {
      uint32_t words[RECORD_WORD_COUNT];
      if (!ReadRecord(address, words))
      {
        continue;
      }
      uint32_t delta = words[RECORD_SEQUENCE] - latest_sequence;
      if (latest_address == 0U || (delta != 0U && delta < 0x80000000U))
      {
        latest_address = address;
        latest_sequence = words[RECORD_SEQUENCE];
        *settings = (WaveformSettings){words[RECORD_FREQ], words[RECORD_DUTY], words[RECORD_AMP]};
      }
    }
  }
}

static bool IsErased(uint32_t address)
{
  const volatile uint32_t *flash = (const volatile uint32_t *)(uintptr_t)address;
  for (uint32_t i = 0; i < RECORD_WORD_COUNT; ++i)
  {
    if (flash[i] != UINT32_MAX)
    {
      return false;
    }
  }
  return true;
}

bool SettingsStore_Save(const WaveformSettings *settings)
{
  uint32_t page = latest_address < SETTINGS_PAGE_1 ? SETTINGS_PAGE_0 : SETTINGS_PAGE_1;
  uint32_t address = latest_address == 0U ? page : latest_address + RECORD_SIZE;
  while (address + RECORD_SIZE <= page + FLASH_PAGE_SIZE && !IsErased(address))
  {
    address += RECORD_SIZE;
  }

  if (HAL_FLASH_Unlock() != HAL_OK)
  {
    return false;
  }
  bool ok = true;
  if (address + RECORD_SIZE > page + FLASH_PAGE_SIZE)
  {
    /* 切到另一页。旧页保留上一条有效记录，直到新页提交成功。 */
    address = page == SETTINGS_PAGE_0 ? SETTINGS_PAGE_1 : SETTINGS_PAGE_0;
    FLASH_EraseInitTypeDef erase = {0};
    erase.TypeErase = FLASH_TYPEERASE_PAGES;
    erase.PageAddress = address;
    erase.NbPages = 1U;
    uint32_t page_error;
    ok = HAL_FLASHEx_Erase(&erase, &page_error) == HAL_OK;
  }

  uint32_t words[RECORD_WORD_COUNT] = {
    SETTINGS_MAGIC, latest_sequence + 1U, settings->frequency_hz,
    settings->duty_permille, settings->amplitude_mv, 0U
  };
  words[RECORD_CRC] = RecordCrc(words);
  for (uint32_t i = RECORD_SEQUENCE; ok && i < RECORD_WORD_COUNT; ++i)
  {
    ok = HAL_FLASH_Program(FLASH_TYPEPROGRAM_WORD, address + i * sizeof(uint32_t), words[i]) == HAL_OK;
  }
  /* 魔数最后写入，掉电时未提交的记录不会被恢复。 */
  if (ok)
  {
    ok = HAL_FLASH_Program(FLASH_TYPEPROGRAM_WORD, address, SETTINGS_MAGIC) == HAL_OK;
  }
  HAL_FLASH_Lock();

  if (ok && ReadRecord(address, words))
  {
    latest_address = address;
    latest_sequence = words[RECORD_SEQUENCE];
    return true;
  }
  return false;
}
