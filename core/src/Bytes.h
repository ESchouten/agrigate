// Bytes as text and as numbers.
#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace agrigate {

/** Little-endian numbers in what a device or a file says. */
inline uint32_t u16(const std::string& d, size_t at) { return (uint8_t)d[at] | (uint32_t)(uint8_t)d[at + 1] << 8; }
inline uint32_t u32(const std::string& d, size_t at) { return u16(d, at) | u16(d, at + 2) << 16; }

/** "0a1f" of two bytes. */
inline std::string hex(const std::string& bytes) {
  static const char* const digits = "0123456789abcdef";
  std::string text;
  for (const unsigned char b : bytes) text += {digits[b >> 4], digits[b & 15]};
  return text;
}

/** And back; no value when [text] is anything else. */
inline std::optional<std::string> unhex(const std::string& text) {
  if (text.size() % 2) return std::nullopt;
  std::string bytes;
  int high = 0;
  for (size_t i = 0; i < text.size(); i++) {
    const char c = text[i];
    const int digit = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
    if (digit < 0) return std::nullopt;
    if (i % 2) bytes += (char)(high << 4 | digit);
    else high = digit;
  }
  return bytes;
}

}  // namespace agrigate
