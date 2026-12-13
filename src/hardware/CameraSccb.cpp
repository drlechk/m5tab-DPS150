#include "hardware/CameraSccbTransfer.h"
#include <M5Unified.h>
#include <new>
extern "C" {
#include <esp_sccb_i2c.h>
#include <esp_sccb_io_interface.h>
esp_err_t __real_sccb_new_i2c_io(i2c_master_bus_handle_t, const sccb_i2c_config_t*, esp_sccb_io_handle_t*);
}
namespace {
struct M5Sccb : esp_sccb_io_t {
  uint8_t address;
  uint32_t frequency;
};
esp_err_t transfer(esp_sccb_io_t* base, const uint8_t* tx, size_t txSize, uint8_t* rx, size_t rxSize) {
  const auto* io = static_cast<M5Sccb*>(base);
  return dps::camera::transfer(M5.In_I2C, io->address, io->frequency, tx, txSize, rx, rxSize) ? ESP_OK
                                                                                              : ESP_FAIL;
}
esp_err_t transmit(esp_sccb_io_t* io, const uint8_t* tx, size_t count, int) {
  return transfer(io, tx, count, nullptr, 0);
}
esp_err_t transmitReceive(esp_sccb_io_t* io, const uint8_t* tx, size_t count, uint8_t* rx, size_t size, int) {
  return transfer(io, tx, count, rx, size);
}
esp_err_t receive(esp_sccb_io_t* io, uint8_t* rx, size_t count, int) {
  return transfer(io, nullptr, 0, rx, count);
}
esp_err_t destroy(esp_sccb_io_t* io) {
  delete static_cast<M5Sccb*>(io);
  return ESP_OK;
}
}  // namespace
// Substitute only the SCCB transport on the existing internal bus. Keep the
// official sensor/ISP/V4L2 implementation and any other I2C buses unmodified.
extern "C" esp_err_t __wrap_sccb_new_i2c_io(i2c_master_bus_handle_t bus, const sccb_i2c_config_t* config,
                                            esp_sccb_io_handle_t* out) {
  if (!config || !out) return ESP_ERR_INVALID_ARG;
  i2c_master_bus_handle_t internal = nullptr;
  if (i2c_master_get_bus_handle(M5.In_I2C.getPort(), &internal) != ESP_OK || bus != internal)
    return __real_sccb_new_i2c_io(bus, config, out);
  if (config->dev_addr_length != I2C_ADDR_BIT_LEN_7 || config->device_address > 127)
    return ESP_ERR_NOT_SUPPORTED;
  auto* io = new (std::nothrow) M5Sccb{};
  if (!io) return ESP_ERR_NO_MEM;
  io->address = config->device_address;
  io->frequency = config->scl_speed_hz;
  io->transmit_reg_a8v8 = io->transmit_reg_a16v8 = io->transmit_reg_a8v16 = transmit;
  io->transmit_reg_a16v16 = io->transmit_reg_a16v32 = io->transmit_reg_a16 = io->transmit_v16 = transmit;
  io->transmit_receive_reg_a8v8 = io->transmit_receive_reg_a16v8 = io->transmit_receive_reg_a8v16 =
      transmitReceive;
  io->transmit_receive_reg_a16v16 = io->transmit_receive_reg_a16v32 = io->transmit_receive_reg_a16 =
      transmitReceive;
  io->receive_v16 = receive;
  io->del = destroy;
  *out = io;
  return ESP_OK;
}
