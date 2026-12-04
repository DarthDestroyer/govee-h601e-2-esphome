#include "govee_h601e.h"

#ifdef USE_ESP32

#include "esphome/core/hal.h"
#include "esphome/core/helpers.h"
#include "esphome/core/log.h"

#include <driver/gpio.h>
#include <esp_heap_caps.h>
#include <soc/spi_struct.h>
#include <cinttypes>
#include <cstring>

namespace esphome::govee_h601e {

static const char *const TAG = "govee_h601e";

static constexpr int SPI_CLOCK_HZ = 3030000;     // Govee: 0x2E4000 - 0x410
static constexpr uint32_t REFRESH_MS = 20;       // Govee: Licht-Thread alle 20 ms
static constexpr uint8_t POWER_OFF_FRAMES = 10;  // Govee: GPIO5 aus nach 10 leeren Frames
static constexpr uint16_t RING_SUM_LIMIT = 280;  // Govee: Summe R+G+B je Ring-LED begrenzt
static constexpr uint32_t DIAG_INTERVAL_MS = 5000;

// ---------------------------------------------------------------------------
// Hub
// ---------------------------------------------------------------------------

void GoveeH601E::setup() {
  // LED-Versorgung: Ausgang, beim Start an (wie Govee)
  gpio_config_t io{};
  io.pin_bit_mask = 1ULL << this->power_pin_;
  io.mode = GPIO_MODE_OUTPUT;
  gpio_config(&io);
  gpio_set_level((gpio_num_t) this->power_pin_, 1);
  this->power_on_ = true;

  this->ring_buf_ = static_cast<uint8_t *>(calloc(1, RING_LEN));
  this->main_buf_ = static_cast<uint8_t *>(calloc(1, MAIN_LEN));
  this->dma_buf_ = static_cast<uint8_t *>(heap_caps_calloc(1, DMA_LEN, MALLOC_CAP_DMA));
  if (this->ring_buf_ == nullptr || this->main_buf_ == nullptr || this->dma_buf_ == nullptr) {
    this->mark_failed(LOG_STR("Speicher"));
    return;
  }

  gpio_set_drive_capability((gpio_num_t) this->main_pin_, GPIO_DRIVE_CAP_3);
  gpio_set_drive_capability((gpio_num_t) this->ring_pin_, GPIO_DRIVE_CAP_3);

  spi_bus_config_t bus{};
  bus.mosi_io_num = this->main_pin_;  // D0
  bus.miso_io_num = this->ring_pin_;  // D1
  bus.sclk_io_num = -1;
  bus.quadwp_io_num = -1;
  bus.quadhd_io_num = -1;
  bus.data4_io_num = -1;
  bus.data5_io_num = -1;
  bus.data6_io_num = -1;
  bus.data7_io_num = -1;
  bus.max_transfer_sz = DMA_LEN * 8;
  bus.flags = SPICOMMON_BUSFLAG_MASTER | SPICOMMON_BUSFLAG_DUAL;
  this->last_err_ = spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO);
  if (this->last_err_ != ESP_OK) {
    this->mark_failed(LOG_STR("spi_bus_initialize"));
    return;
  }

  spi_device_interface_config_t dev{};
  dev.mode = 0;
  dev.clock_speed_hz = SPI_CLOCK_HZ;
  dev.spics_io_num = -1;
  dev.flags = SPI_DEVICE_HALFDUPLEX;
  dev.queue_size = 4;
  this->last_err_ = spi_bus_add_device(SPI2_HOST, &dev, &this->spi_);
  if (this->last_err_ != ESP_OK) {
    this->mark_failed(LOG_STR("spi_bus_add_device"));
    return;
  }
  // Ruhepegel wie Govee: D0 (Hauptlicht) LOW, D1 (Ring) HIGH
  GPSPI2.ctrl.d_pol = 0;
  GPSPI2.ctrl.q_pol = 1;

  this->show_();
}

void GoveeH601E::set_main(uint16_t r, uint16_t g, uint16_t b, uint16_t w1, uint16_t w2) {
  const uint16_t v[5] = {r, g, b, w1, w2};
  if (memcmp(v, this->main_, sizeof(v)) != 0) {
    memcpy(this->main_, v, sizeof(v));
    this->dirty_ = true;
  }
}

void GoveeH601E::flash_ring(uint8_t r, uint8_t g, uint8_t b, uint8_t count, uint16_t on_ms, uint16_t off_ms) {
  this->flash_color_[0] = r;
  this->flash_color_[1] = g;
  this->flash_color_[2] = b;
  this->flash_count_ = count == 0 ? 1 : count;
  this->flash_on_ms_ = on_ms;
  this->flash_off_ms_ = off_ms;
  this->flash_active_ = true;
  this->flash_started_ = false;
  this->dirty_ = true;
}

void GoveeH601E::loop() {
  const uint32_t now = millis();
  if (this->flash_active_ && this->flash_started_) {
    const uint32_t period = this->flash_on_ms_ + this->flash_off_ms_;
    const uint32_t elapsed = now - this->flash_start_;
    if (elapsed >= period * this->flash_count_) {
      this->flash_active_ = false;
      this->dirty_ = true;
    } else if ((elapsed % period < this->flash_on_ms_) != this->flash_lit_) {
      this->dirty_ = true;  // Phasenwechsel an/aus
    }
  }
  if (this->dirty_ || now - this->last_show_ >= REFRESH_MS)
    this->show_();
  if (this->diag_ != nullptr && now - this->last_diag_ >= DIAG_INTERVAL_MS) {
    this->last_diag_ = now;
    this->publish_diag_();
  }
}

void GoveeH601E::update_power_() {
  bool any = false;
  for (auto v : this->main_)
    any |= v != 0;
  for (auto &p : this->ring_)
    any |= (p[0] | p[1] | p[2]) != 0;
  any |= this->flash_active_;

  if (any) {
    this->zero_frames_ = 0;
    if (!this->power_on_) {
      gpio_set_level((gpio_num_t) this->power_pin_, 1);
      this->power_on_ = true;
    }
  } else if (this->zero_frames_ < POWER_OFF_FRAMES) {
    this->zero_frames_++;
  } else if (this->power_on_) {
    gpio_set_level((gpio_num_t) this->power_pin_, 0);
    this->power_on_ = false;
  }
}

void GoveeH601E::show_() {
  if (this->spi_ == nullptr)
    return;
  this->dirty_ = false;
  if (this->flash_active_) {
    if (!this->flash_started_) {
      this->flash_started_ = true;
      this->flash_start_ = millis();
    }
    this->flash_lit_ = (millis() - this->flash_start_) % (this->flash_on_ms_ + this->flash_off_ms_) < this->flash_on_ms_;
  }
  this->update_power_();

  // Chip 0 = R,G,B,W1,W1 / Chip 1 = R,G,B,W2,W2
  const uint16_t chips[MAIN_CHIPS][5] = {
      {this->main_[0], this->main_[1], this->main_[2], this->main_[3], this->main_[3]},
      {this->main_[0], this->main_[1], this->main_[2], this->main_[4], this->main_[4]},
  };
  uint8_t ring[RING_LEDS][3];
  for (int i = 0; i < RING_LEDS; i++) {
    static const uint8_t BLACK[3] = {0, 0, 0};
    const uint8_t *src = this->ring_[i];
    if (this->flash_active_)
      src = this->flash_lit_ ? this->flash_color_ : BLACK;
    uint16_t r = src[0], g = src[1], b = src[2];
    const uint16_t sum = r + g + b;
    if (sum > RING_SUM_LIMIT) {
      r = r * RING_SUM_LIMIT / sum;
      g = g * RING_SUM_LIMIT / sum;
      b = b * RING_SUM_LIMIT / sum;
    }
    ring[i][0] = r;
    ring[i][1] = g;
    ring[i][2] = b;
  }

  encode_main(this->main_buf_, chips, MAIN_CHIPS, this->current_);
  encode_ring(this->ring_buf_, ring);
  interleave(this->dma_buf_, this->ring_buf_, RING_LEN, this->main_buf_, MAIN_LEN);

  spi_transaction_t t{};
  t.flags = SPI_TRANS_MODE_DIO;
  t.length = DMA_LEN * 8;
  t.tx_buffer = this->dma_buf_;
  this->last_err_ = spi_device_polling_transmit(this->spi_, &t);
  this->frames_++;
  this->last_show_ = millis();
}

void GoveeH601E::publish_diag_() {
  char buf[128];
  snprintf(buf, sizeof(buf), "SPI %s | Frames %" PRIu32 " | Power %s | Main %04X %04X %04X %04X %04X",
           esp_err_to_name(this->last_err_), this->frames_, ONOFF(this->power_on_), this->main_[0], this->main_[1],
           this->main_[2], this->main_[3], this->main_[4]);
  this->diag_->publish_state(buf);
}

void GoveeH601E::dump_config() {
  ESP_LOGCONFIG(TAG,
                "Govee H601E (SPI2 Dual-Modus):\n"
                "  Hauptlicht: GPIO%u (2x SM18635E)\n"
                "  Ring: GPIO%u (%u LEDs)\n"
                "  LED-Power: GPIO%u\n"
                "  Strom R/G/B/W1/W2: %u/%u/%u/%u/%u",
                this->main_pin_, this->ring_pin_, RING_LEDS, this->power_pin_, this->current_[0], this->current_[1],
                this->current_[2], this->current_[3], this->current_[4]);
  if (this->is_failed())
    ESP_LOGE(TAG, "  Setup fehlgeschlagen: %s", esp_err_to_name(this->last_err_));
}

void GoveeH601E::keep_effect(light::LightState *state) {
  state->add_remote_values_listener(new EffectKeeper(this, state));  // NOLINT – lebt so lange wie das Gerät
}

// ---------------------------------------------------------------------------
// Effekt-Gedächtnis
// ---------------------------------------------------------------------------

void EffectKeeper::on_light_remote_values_update() {
  const bool on = this->state_->remote_values.is_on();
  const uint32_t effect = this->state_->get_current_effect_index();

  if (on && !this->was_on_) {
    // gerade eingeschaltet
    if (effect == 0 && this->remembered_ != 0) {
      const uint32_t idx = this->remembered_;
      light::LightState *state = this->state_;
      this->hub_->run_later([state, idx]() {
        if (state->remote_values.is_on() && state->get_current_effect_index() == 0)
          state->make_call().set_effect(idx).perform();
      });
    } else {
      this->remembered_ = effect;
    }
  } else if (on) {
    // läuft bereits: bewusste Effekt-Wahl (auch "None") übernehmen
    this->remembered_ = effect;
  }
  this->was_on_ = on;
}

// ---------------------------------------------------------------------------
// Hauptlicht
// ---------------------------------------------------------------------------

static uint16_t to_u16(float v) {
  if (v <= 0.0f)
    return 0;
  if (v >= 1.0f)
    return 0xFFFF;
  return static_cast<uint16_t>(v * 65535.0f + 0.5f);
}

light::LightTraits GoveeH601EMainLight::get_traits() {
  auto traits = light::LightTraits();
  traits.set_supported_color_modes({light::ColorMode::RGB, light::ColorMode::COLD_WARM_WHITE});
  traits.set_min_mireds(this->cold_mireds_);
  traits.set_max_mireds(this->warm_mireds_);
  return traits;
}

void GoveeH601EMainLight::write_state(light::LightState *state) {
  float r, g, b, cw, ww;
  state->current_values_as_rgbww(&r, &g, &b, &cw, &ww, false);
  const float w1 = this->white_1_is_cold_ ? cw : ww;
  const float w2 = this->white_1_is_cold_ ? ww : cw;
  this->hub_->set_main(to_u16(r), to_u16(g), to_u16(b), to_u16(w1), to_u16(w2));
}

// ---------------------------------------------------------------------------
// Ring
// ---------------------------------------------------------------------------

void GoveeH601ERingLight::setup() {
  RAMAllocator<uint8_t> allocator(RAMAllocator<uint8_t>::ALLOC_INTERNAL);
  if (!this->accessor_rgb_.allocate(allocator, RING_LEDS)) {
    this->mark_failed(LOG_STR("Speicher"));
    return;
  }
  this->accessor_ = &this->accessor_rgb_;
}

void GoveeH601ERingLight::write_state(light::LightState *state) {
  this->mark_shown_();
  memcpy(this->hub_->ring_buffer(), this->accessor_rgb_.color_data, RING_LEDS * 3);
  this->hub_->mark_dirty();
}

}  // namespace esphome::govee_h601e

#endif  // USE_ESP32
