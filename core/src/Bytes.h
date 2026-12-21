// Little-endian numbers in what a device or a file says.
#pragma once

#include <cstdint>
#include <string>

namespace agrigate {

inline uint32_t u16(const std::string& d, size_t at) { return (uint8_t)d[at] | (uint32_t)(uint8_t)d[at + 1] << 8; }
inline uint32_t u32(const std::string& d, size_t at) { return u16(d, at) | u16(d, at + 2) << 16; }

}  // namespace agrigate
