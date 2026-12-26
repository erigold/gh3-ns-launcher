#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#ifdef __SWITCH__
extern "C" {
#include <switch/crypto/sha256.h>
}
#endif

namespace install {

class Sha256 {
public:
    Sha256() { reset(); }

    void reset() {
#ifdef __SWITCH__
        sha256ContextCreate(&ctx_);
#else
        state_ = {0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
                  0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u};
        totalBits_ = 0;
        buffered_ = 0;
#endif
    }

    void update(const uint8_t* data, size_t len) {
        if (!len) return;
#ifdef __SWITCH__
        sha256ContextUpdate(&ctx_, data, len);
#else
        totalBits_ += static_cast<uint64_t>(len) * 8u;
        size_t offset = 0;
        if (buffered_ > 0) {
            size_t take = 64u - buffered_;
            if (take > len) take = len;
            std::memcpy(block_.data() + buffered_, data, take);
            buffered_ += take;
            offset += take;
            if (buffered_ == 64u) {
                compress(block_.data());
                buffered_ = 0;
            }
        }
        while (offset + 64u <= len) {
            compress(data + offset);
            offset += 64u;
        }
        if (offset < len) {
            buffered_ = len - offset;
            std::memcpy(block_.data(), data + offset, buffered_);
        }
#endif
    }

    std::array<uint8_t, 32> finish() {
        std::array<uint8_t, 32> out{};
#ifdef __SWITCH__
        sha256ContextGetHash(&ctx_, out.data());
#else
        block_[buffered_++] = 0x80u;
        if (buffered_ > 56u) {
            std::memset(block_.data() + buffered_, 0, 64u - buffered_);
            compress(block_.data());
            buffered_ = 0;
        }
        std::memset(block_.data() + buffered_, 0, 56u - buffered_);
        for (int i = 0; i < 8; ++i) {
            block_[56u + i] = static_cast<uint8_t>((totalBits_ >> (56 - 8 * i)) & 0xffu);
        }
        compress(block_.data());
        for (size_t i = 0; i < 8; ++i) {
            out[i * 4 + 0] = static_cast<uint8_t>((state_[i] >> 24) & 0xffu);
            out[i * 4 + 1] = static_cast<uint8_t>((state_[i] >> 16) & 0xffu);
            out[i * 4 + 2] = static_cast<uint8_t>((state_[i] >> 8) & 0xffu);
            out[i * 4 + 3] = static_cast<uint8_t>(state_[i] & 0xffu);
        }
#endif
        return out;
    }

    static std::string toHex(const std::array<uint8_t, 32>& digest) {
        char buf[65];
        for (size_t i = 0; i < 32; ++i) {
            std::snprintf(buf + i * 2, 3, "%02x", digest[i]);
        }
        buf[64] = '\0';
        return std::string(buf, 64);
    }

private:
#ifdef __SWITCH__
    Sha256Context ctx_{};
#else
    static uint32_t rotr(uint32_t x, uint32_t n) { return (x >> n) | (x << (32u - n)); }

    void compress(const uint8_t* chunk) {
        static constexpr std::array<uint32_t, 64> k = {
            0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u,
            0x923f82a4u, 0xab1c5ed5u, 0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u,
            0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u, 0xe49b69c1u, 0xefbe4786u,
            0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
            0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u,
            0x06ca6351u, 0x14292967u, 0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u,
            0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u, 0xa2bfe8a1u, 0xa81a664bu,
            0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
            0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au,
            0x5b9cca4fu, 0x682e6ff3u, 0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u,
            0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u};
        uint32_t w[64];
        for (int i = 0; i < 16; ++i) {
            w[i] = (uint32_t(chunk[i * 4 + 0]) << 24) | (uint32_t(chunk[i * 4 + 1]) << 16) |
                   (uint32_t(chunk[i * 4 + 2]) << 8) | uint32_t(chunk[i * 4 + 3]);
        }
        for (int i = 16; i < 64; ++i) {
            uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
            uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint32_t a = state_[0], b = state_[1], c = state_[2], d = state_[3];
        uint32_t e = state_[4], f = state_[5], g = state_[6], h = state_[7];
        for (int i = 0; i < 64; ++i) {
            uint32_t s1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
            uint32_t ch = (e & f) ^ ((~e) & g);
            uint32_t t1 = h + s1 + ch + k[i] + w[i];
            uint32_t s0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
            uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            uint32_t t2 = s0 + maj;
            h = g;
            g = f;
            f = e;
            e = d + t1;
            d = c;
            c = b;
            b = a;
            a = t1 + t2;
        }
        state_[0] += a;
        state_[1] += b;
        state_[2] += c;
        state_[3] += d;
        state_[4] += e;
        state_[5] += f;
        state_[6] += g;
        state_[7] += h;
    }

    std::array<uint32_t, 8> state_{};
    std::array<uint8_t, 64> block_{};
    uint64_t totalBits_ = 0;
    size_t buffered_ = 0;
#endif
};

} // namespace install
