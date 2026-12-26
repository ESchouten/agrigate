// SHA-256 (FIPS 180-4), for the login: CRV wants proof that who ends it began it (PKCE, RFC 7636).
#pragma once

#include <array>
#include <cstdint>
#include <string>

namespace agrigate {
namespace crv {

inline std::string sha256(std::string text) {
  static constexpr uint32_t k[64] = {
      0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
      0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
      0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
      0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
  std::array<uint32_t, 8> h = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
  const auto right = [](uint32_t x, int n) { return x >> n | x << (32 - n); };
  const uint64_t bits = (uint64_t)text.size() * 8;
  text += (char)0x80;
  while (text.size() % 64 != 56) text += (char)0;
  for (int i = 56; i >= 0; i -= 8) text += (char)(bits >> i);
  for (size_t at = 0; at < text.size(); at += 64) {
    uint32_t w[64];
    for (size_t i = 0; i < 16; i++) {
      w[i] = 0;
      for (size_t b = 0; b < 4; b++) w[i] = w[i] << 8 | (uint8_t)text[at + i * 4 + b];
    }
    for (size_t i = 16; i < 64; i++)
      w[i] = w[i - 16] + (right(w[i - 15], 7) ^ right(w[i - 15], 18) ^ w[i - 15] >> 3) + w[i - 7] + (right(w[i - 2], 17) ^ right(w[i - 2], 19) ^ w[i - 2] >> 10);
    std::array<uint32_t, 8> v = h;
    for (size_t i = 0; i < 64; i++) {
      const uint32_t one = v[7] + (right(v[4], 6) ^ right(v[4], 11) ^ right(v[4], 25)) + ((v[4] & v[5]) ^ (~v[4] & v[6])) + k[i] + w[i];
      const uint32_t two = (right(v[0], 2) ^ right(v[0], 13) ^ right(v[0], 22)) + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
      v = {one + two, v[0], v[1], v[2], v[3] + one, v[4], v[5], v[6]};
    }
    for (size_t i = 0; i < 8; i++) h[i] += v[i];
  }
  std::string digest;
  for (const uint32_t word : h)
    for (int i = 24; i >= 0; i -= 8) digest += (char)(word >> i);
  return digest;
}

/** As in an address: without "+", "/" and "=". */
inline std::string base64url(const std::string& bytes) {
  static const char* const k = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
  std::string o;
  uint32_t held = 0;
  int bits = 0;
  for (const unsigned char c : bytes) {
    held = held << 8 | c;
    for (bits += 8; bits >= 6; bits -= 6) o += k[held >> (bits - 6) & 63];
  }
  if (bits) o += k[held << (6 - bits) & 63];
  return o;
}

/** And back, up to what is not of it. */
inline std::string fromBase64url(const std::string& text) {
  std::string o;
  uint32_t held = 0;
  int bits = 0;
  for (const char c : text) {
    const int six = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '-' ? 62 : c == '_' ? 63 : -1;
    if (six < 0) break;
    held = held << 6 | (uint32_t)six;
    if ((bits += 6) >= 8) o += (char)(held >> (bits -= 8) & 255);
  }
  return o;
}

}  // namespace crv
}  // namespace agrigate
