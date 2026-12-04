#pragma once

#ifdef USE_ESP32

#include "esphome/core/component.h"
#include "esphome/components/light/addressable_light.h"
#include "esphome/components/light/light_output.h"
#include "esphome/components/light/light_state.h"
#include "esphome/components/text_sensor/text_sensor.h"
#include "h601e_encoder.h"

#include <driver/spi_master.h>

namespace esphome::govee_h601e {

class GoveeH601E;

/// Merkt sich den zuletzt gewählten Effekt und startet ihn wieder, wenn das Licht aus dem
/// ausgeschalteten Zustand ohne Effekt-Angabe eingeschaltet wird (auch mit Helligkeit/Farbe).
class EffectKeeper : public light::LightRemoteValuesListener {
 public:
  EffectKeeper(GoveeH601E *hub, light::LightState *state) : hub_(hub), state_(state) {}
  void on_light_remote_values_update() override;

 protected:
  GoveeH601E *hub_;
  light::LightState *state_;
  uint32_t remembered_{0};
  bool was_on_{false};
};

/// Treiber-Hub: ein SPI-Bus im Dual-Modus für Hauptlicht und Ring, exakt wie die Govee-Firmware 1.00.29.
class GoveeH601E : public Component {
 public:
  void setup() override;
  void loop() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::HARDWARE; }

  void set_pins(uint8_t main_pin, uint8_t ring_pin, uint8_t power_pin) {
    this->main_pin_ = main_pin;
    this->ring_pin_ = ring_pin;
    this->power_pin_ = power_pin;
  }
  void set_currents(uint8_t r, uint8_t g, uint8_t b, uint8_t w1, uint8_t w2) {
    this->current_[0] = r;
    this->current_[1] = g;
    this->current_[2] = b;
    this->current_[3] = w1;
    this->current_[4] = w2;
  }
  void set_diag_sensor(text_sensor::TextSensor *sensor) { this->diag_ = sensor; }

  /// Hauptlicht: 16-Bit-Werte R, G, B, Weiß 1 (Chip 0), Weiß 2 (Chip 1)
  void set_main(uint16_t r, uint16_t g, uint16_t b, uint16_t w1, uint16_t w2);
  /// Ring: Puffer mit RING_LEDS x {R, G, B}, wird im nächsten Frame übernommen
  uint8_t (*ring_buffer())[3] { return this->ring_; }
  void mark_dirty() { this->dirty_ = true; }
  /// Effekt-Gedächtnis für ein Licht aktivieren (Option keep_effect)
  void keep_effect(light::LightState *state);
  /// Funktion im nächsten Loop ausführen (für EffectKeeper)
  void run_later(std::function<void()> &&f) { this->defer(std::move(f)); }
  /// Ring `count` mal in einer Farbe blinken lassen, ohne den Lichtzustand zu verändern (z. B. Reset-Rückmeldung).
  /// Die Zeit startet erst mit dem ersten gesendeten Frame, damit das Blinken auch direkt nach dem Booten sichtbar ist.
  void flash_ring(uint8_t r, uint8_t g, uint8_t b, uint8_t count = 1, uint16_t on_ms = 300, uint16_t off_ms = 300);

 protected:
  void show_();
  void update_power_();
  void publish_diag_();

  uint8_t main_pin_{1};
  uint8_t ring_pin_{10};
  uint8_t power_pin_{5};
  uint8_t current_[5]{18, 18, 18, 25, 25};

  uint16_t main_[5]{};
  uint8_t ring_[RING_LEDS][3]{};
  bool dirty_{true};
  uint8_t flash_color_[3]{};
  uint8_t flash_count_{0};
  uint16_t flash_on_ms_{0};
  uint16_t flash_off_ms_{0};
  uint32_t flash_start_{0};
  bool flash_active_{false};
  bool flash_started_{false};
  bool flash_lit_{false};
  bool power_on_{false};
  uint8_t zero_frames_{0};

  uint8_t *ring_buf_{nullptr};
  uint8_t *main_buf_{nullptr};
  uint8_t *dma_buf_{nullptr};
  spi_device_handle_t spi_{nullptr};
  esp_err_t last_err_{ESP_OK};
  uint32_t frames_{0};
  uint32_t last_show_{0};
  uint32_t last_diag_{0};
  text_sensor::TextSensor *diag_{nullptr};
};

/// Hauptlicht (RGB + Kalt-/Warmweiß, 16 Bit)
class GoveeH601EMainLight : public light::LightOutput {
 public:
  explicit GoveeH601EMainLight(GoveeH601E *hub) : hub_(hub) {}
  void set_mireds(float cold, float warm) {
    this->cold_mireds_ = cold;
    this->warm_mireds_ = warm;
  }
  void set_white_1_is_cold(bool cold) { this->white_1_is_cold_ = cold; }
  light::LightTraits get_traits() override;
  void write_state(light::LightState *state) override;

 protected:
  GoveeH601E *hub_;
  float cold_mireds_{153.8f};
  float warm_mireds_{370.4f};
  bool white_1_is_cold_{false};
};

/// Außenring (26 adressierbare RGB-LEDs, Effekte möglich)
class GoveeH601ERingLight : public light::AddressableLight {
 public:
  explicit GoveeH601ERingLight(GoveeH601E *hub) : hub_(hub) {}
  void setup() override;
  void write_state(light::LightState *state) override;
  int32_t size() const override { return RING_LEDS; }
  light::LightTraits get_traits() override { return this->accessor_rgb_.channel_colors.traits(); }
  void clear_effect_data() override { this->accessor_rgb_.clear_effect_data(RING_LEDS); }
  float get_setup_priority() const override { return setup_priority::HARDWARE; }

 protected:
  GoveeH601E *hub_;
  // Puffer in Reihenfolge R, G, B; die GRB-Reihenfolge auf der Leitung erledigt der Encoder
  light::CorrectedBufferColorAccessor accessor_rgb_{nullptr, nullptr, {0, 1, 2}, &this->correction_};
};

}  // namespace esphome::govee_h601e

#endif  // USE_ESP32
