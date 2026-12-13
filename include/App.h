#pragma once
#include "control/Controller.h"
#include <atomic>
#include "network/DpsNetwork.h"
namespace dps {
void startUsb(bool power);
int scriptGpio(int pin, PinMode mode);
void loadScripts();
void showSplash();
void initUi(Sample* scratch);
void refreshUi(uint32_t now, int battery);
}  // namespace dps
