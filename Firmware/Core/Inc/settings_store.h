#ifndef SETTINGS_STORE_H
#define SETTINGS_STORE_H

#include "waveform.h"

/* 若两页均无有效记录，保留调用者提供的默认值。 */
void SettingsStore_Load(WaveformSettings *settings);
bool SettingsStore_Save(const WaveformSettings *settings);

#endif
