#pragma once

#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>

/// MD5 nach RFC 1321 für Tests und Simulator. Das Display rechnet mit dem MD5Builder von Arduino.
inline void md5Of(const std::string & text, uint8_t (&out)[16]) {
    static const int kShift[4][4] = {{7, 12, 17, 22}, {5, 9, 14, 20}, {4, 11, 16, 23}, {6, 10, 15, 21}};
    std::string      data         = text;
    data += '\x80';
    data.resize((data.size() + 8 + 63) / 64 * 64);
    for (int i = 0; i < 8; i++) {
        data[data.size() - 8 + i] = static_cast<char>((uint64_t{text.size()} * 8) >> (8 * i));
    }
    uint32_t state[4] = {0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476};
    for (size_t block = 0; block < data.size(); block += 64) {
        uint32_t m[16];
        for (int i = 0; i < 16; i++) {
            m[i] = 0;
            for (int k = 0; k < 4; k++) {
                m[i] |= uint32_t{static_cast<uint8_t>(data[block + 4 * i + k])} << (8 * k);
            }
        }
        uint32_t a = state[0], b = state[1], c = state[2], d = state[3];
        for (int i = 0; i < 64; i++) {
            uint32_t f;
            int      g;
            switch (i / 16) {
            case 0:
                f = (b & c) | (~b & d), g = i;
                break;
            case 1:
                f = (d & b) | (~d & c), g = (5 * i + 1) % 16;
                break;
            case 2:
                f = b ^ c ^ d, g = (3 * i + 5) % 16;
                break;
            default:
                f = c ^ (b | ~d), g = 7 * i % 16;
            }
            f += a + static_cast<uint32_t>(std::floor(std::fabs(std::sin(i + 1.0)) * 4294967296.0)) + m[g];
            const int shift = kShift[i / 16][i % 4];
            a = d, d = c, c = b, b += f << shift | f >> (32 - shift);
        }
        state[0] += a, state[1] += b, state[2] += c, state[3] += d;
    }
    for (int i = 0; i < 16; i++) {
        out[i] = static_cast<uint8_t>(state[i / 4] >> (8 * (i % 4)));
    }
}

inline std::string md5Text(const std::string & text) {
    uint8_t sum[16];
    md5Of(text, sum);
    std::string out;
    for (const uint8_t byte : sum) {
        out += "0123456789abcdef"[byte >> 4];
        out += "0123456789abcdef"[byte & 15];
    }
    return out;
}
