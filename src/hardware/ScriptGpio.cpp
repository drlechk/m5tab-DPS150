#include "App.h"
#include <driver/gpio.h>

namespace dps {
int scriptGpio(int pin, PinMode mode) {
  const auto gpio = static_cast<gpio_num_t>(pin);
  if (mode != PinMode::Sample) {
    if (!Trigger::supported(pin)) return -1;
    bool output = mode == PinMode::OutputLow || mode == PinMode::OutputHigh;
    if (output || mode == PinMode::DisableOutput) {
      if (gpio_set_level(gpio, mode == PinMode::OutputHigh) != ESP_OK) return -1;
    }
    gpio_config_t config{};
    config.pin_bit_mask = 1ULL << pin;
    config.mode = output ? GPIO_MODE_OUTPUT : GPIO_MODE_INPUT;
    config.pull_up_en = mode == PinMode::PullUp ? GPIO_PULLUP_ENABLE : GPIO_PULLUP_DISABLE;
    config.pull_down_en = (mode == PinMode::PullDown || mode == PinMode::DisableOutput)
                              ? GPIO_PULLDOWN_ENABLE
                              : GPIO_PULLDOWN_DISABLE;
    if (gpio_config(&config) != ESP_OK) return -1;
  }
  return gpio_get_level(gpio);
}
}  // namespace dps
