#pragma once

// Encoder für die Govee H601E – byte-identisch zur Govee-Firmware 1.00.29
// (verifiziert per Emulation der Original-Funktionen 0x4202b39e..0x4202b86c).
//
// Ein SPI-Bus im Dual-Modus (3,03 MHz): D0 = Hauptlicht, D1 = Ring.
// Jedes Datenbit = 1 Nibble (4 SPI-Takte), MSB zuerst. Reine Funktionen ohne
// ESPHome-/IDF-Abhängigkeit, damit am PC testbar.

#include <cstddef>
#include <cstdint>

namespace esphome::govee_h601e {

static constexpr uint8_t RING_LEDS = 26;
static constexpr uint8_t MAIN_CHIPS = 2;
static constexpr size_t RING_LEN = RING_LEDS * 12;        // 312 Byte
static constexpr size_t MAIN_LEN = MAIN_CHIPS * 48 + 29;  // 125 Byte
static constexpr size_t DMA_LEN = 2 * (RING_LEN > MAIN_LEN ? RING_LEN : MAIN_LEN);  // 624 Byte

/// Ring (WS2812-artig): '1' = 1100, '0' = 1000; Reihenfolge auf der Leitung G, R, B.
inline void encode_ring(uint8_t *out, const uint8_t (*rgb)[3]) {
  for (int i = 0; i < RING_LEDS; i++) {
    const uint8_t v[3] = {rgb[i][1], rgb[i][0], rgb[i][2]};
    for (uint8_t c : v) {
      for (int b = 0; b < 4; b++) {
        const uint8_t hi = ((c >> (7 - 2 * b)) & 1) ? 0xC : 0x8;
        const uint8_t lo = ((c >> (6 - 2 * b)) & 1) ? 0xC : 0x8;
        *out++ = static_cast<uint8_t>(hi << 4 | lo);
      }
    }
  }
}

/// Hauptlicht (2x SM18635E): '1' = 1110, '0' = 1000.
///   Sync-Header FF FF FF FF 00 (16 us HIGH + 4 us LOW, Datenraten-Erkennung)
///   je Chip: 0x96 | 5x 16 Bit (R, G, B, W, Y) | 0x00
///   Abschluss: 0xE1 | 5x 6 Bit Stromverstärkung | 10 Bit Steuerung (0x220)
inline void encode_main(uint8_t *out, const uint16_t (*chip_vals)[5], uint8_t chips, const uint8_t current[5]) {
  size_t n = 0;
  out[n++] = 0xFF;
  out[n++] = 0xFF;
  out[n++] = 0xFF;
  out[n++] = 0xFF;
  out[n++] = 0x00;

  bool half = false;
  auto put_bits = [&](uint64_t value, int bits) {
    for (int i = bits - 1; i >= 0; i--) {
      const uint8_t nib = ((value >> i) & 1) ? 0xE : 0x8;
      if (!half) {
        out[n] = nib << 4;
      } else {
        out[n++] |= nib;
      }
      half = !half;
    }
  };

  for (uint8_t c = 0; c < chips; c++) {
    put_bits(0x96, 8);
    for (int k = 0; k < 5; k++)
      put_bits(chip_vals[c][k], 16);
    put_bits(0x00, 8);
  }

  uint64_t reg = (uint64_t) 0xE1 << 40;
  for (int k = 0; k < 5; k++)
    reg |= (uint64_t) (current[k] & 0x3F) << (34 - 6 * k);
  reg |= 0x220;
  put_bits(reg, 48);
}

/// Verschränkung für den Dual-Modus: Ring-Bit -> ungerade Position (D1), Hauptlicht-Bit -> gerade (D0).
inline void interleave(uint8_t *dma, const uint8_t *ring, size_t ring_len, const uint8_t *main, size_t main_len) {
  const size_t n = ring_len > main_len ? ring_len : main_len;
  for (size_t i = 0; i < n; i++) {
    const uint8_t r = i < ring_len ? ring[i] : 0;
    const uint8_t m = i < main_len ? main[i] : 0;
    uint8_t hi = 0, lo = 0;
    for (int b = 0; b < 4; b++) {
      lo |= (((r >> b) & 1) << (2 * b + 1)) | (((m >> b) & 1) << (2 * b));
      hi |= (((r >> (b + 4)) & 1) << (2 * b + 1)) | (((m >> (b + 4)) & 1) << (2 * b));
    }
    dma[2 * i] = hi;
    dma[2 * i + 1] = lo;
  }
}

}  // namespace esphome::govee_h601e
