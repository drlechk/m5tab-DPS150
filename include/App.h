#pragma once
#include "Controller.h"
#include <atomic>
#include "DpsNetwork.h"
namespace dps {
void startUsb(bool power);
void initUi(Sample* scratch);
void refreshUi(uint32_t now, int battery);
}  // namespace dps
