#include "doctest.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <string>
#include <vector>

#include "core/qr_scan.h"

namespace {

// A minimal QR encoder for the tests only: version 1 (21x21), error
// correction L, byte mode, mask 0. Up to 17 bytes. Follows ISO 18004.
using Grid = std::array<std::array<bool, 21>, 21>;  // [y][x], true = dark
constexpr int kSize = 21;

uint8_t GfMultiply(uint8_t a, uint8_t b) {
    int z = 0;
    for (int i = 7; i >= 0; i--) {
        z = (z << 1) ^ ((z >> 7) * 0x11D);
        z ^= ((b >> i) & 1) * a;
    }
    return static_cast<uint8_t>(z);
}

std::vector<uint8_t> ReedSolomon(const std::vector<uint8_t>& data, int degree) {
    std::vector<uint8_t> divisor(degree, 0);
    divisor.back() = 1;
    uint8_t root = 1;
    for (int i = 0; i < degree; i++) {
        for (int j = 0; j < degree; j++) {
            divisor[j] = GfMultiply(divisor[j], root);
            if (j + 1 < degree) divisor[j] ^= divisor[j + 1];
        }
        root = GfMultiply(root, 2);
    }
    std::vector<uint8_t> result(degree, 0);
    for (const uint8_t b : data) {
        const uint8_t factor = b ^ result.front();
        result.erase(result.begin());
        result.push_back(0);
        for (int i = 0; i < degree; i++) result[i] ^= GfMultiply(divisor[i], factor);
    }
    return result;
}

Grid EncodeQr(const std::string& text) {
    REQUIRE(text.size() <= 17);
    // Data: mode 0100, 8-bit count, the bytes, terminator, pad bytes (19 codewords).
    std::vector<bool> bits;
    const auto put = [&bits](int value, int count) {
        for (int i = count - 1; i >= 0; i--) bits.push_back(((value >> i) & 1) != 0);
    };
    put(4, 4);
    put(static_cast<int>(text.size()), 8);
    for (const char c : text) put(static_cast<uint8_t>(c), 8);
    put(0, std::min<int>(4, 19 * 8 - static_cast<int>(bits.size())));
    while (bits.size() % 8) bits.push_back(false);
    std::vector<uint8_t> codewords;
    for (size_t i = 0; i < bits.size(); i += 8) {
        uint8_t b = 0;
        for (size_t j = 0; j < 8; j++) b = static_cast<uint8_t>(b << 1 | bits[i + j]);
        codewords.push_back(b);
    }
    for (uint8_t pad = 0xEC; codewords.size() < 19; pad ^= 0xEC ^ 0x11) codewords.push_back(pad);
    const std::vector<uint8_t> ecc = ReedSolomon(codewords, 7);
    codewords.insert(codewords.end(), ecc.begin(), ecc.end());

    Grid dark{}, function{};
    const auto set = [&](int x, int y, bool on) {
        dark[y][x] = on;
        function[y][x] = true;
    };
    for (int i = 0; i < kSize; i++) {  // timing patterns
        set(6, i, i % 2 == 0);
        set(i, 6, i % 2 == 0);
    }
    for (const auto [cx, cy] : {std::pair{3, 3}, std::pair{kSize - 4, 3}, std::pair{3, kSize - 4}}) {
        for (int dy = -4; dy <= 4; dy++) {
            for (int dx = -4; dx <= 4; dx++) {
                const int x = cx + dx, y = cy + dy, dist = std::max(std::abs(dx), std::abs(dy));
                if (x >= 0 && x < kSize && y >= 0 && y < kSize) set(x, y, dist != 2 && dist != 4);
            }
        }
    }
    // Format: level L (01), mask 0, BCH(15,5), XOR 0x5412.
    const int format = 1 << 3;
    int rem = format;
    for (int i = 0; i < 10; i++) rem = (rem << 1) ^ ((rem >> 9) * 0x537);
    const int formatBits = (format << 10 | rem) ^ 0x5412;
    const auto bit = [formatBits](int i) { return ((formatBits >> i) & 1) != 0; };
    for (int i = 0; i <= 5; i++) set(8, i, bit(i));
    set(8, 7, bit(6));
    set(8, 8, bit(7));
    set(7, 8, bit(8));
    for (int i = 9; i < 15; i++) set(14 - i, 8, bit(i));
    for (int i = 0; i < 8; i++) set(kSize - 1 - i, 8, bit(i));
    for (int i = 8; i < 15; i++) set(8, kSize - 15 + i, bit(i));
    set(8, kSize - 8, true);  // the dark module

    // Codewords in the zigzag, then mask 0 ((x + y) even flips).
    size_t i = 0;
    for (int right = kSize - 1; right >= 1; right -= 2) {
        if (right == 6) right = 5;
        for (int vert = 0; vert < kSize; vert++) {
            for (int j = 0; j < 2; j++) {
                const int x = right - j;
                const bool upward = ((right + 1) & 2) == 0;
                const int y = upward ? kSize - 1 - vert : vert;
                if (function[y][x] || i >= codewords.size() * 8) continue;
                dark[y][x] = ((codewords[i >> 3] >> (7 - (i & 7))) & 1) != 0;
                i++;
            }
        }
    }
    for (int y = 0; y < kSize; y++)
        for (int x = 0; x < kSize; x++)
            if (!function[y][x] && (x + y) % 2 == 0) dark[y][x] = !dark[y][x];
    return dark;
}

// A YUY2 frame, mid-grey, with the code drawn at (left, top), `scale` pixels
// a module, white quiet zone of four modules, limited-range black and white.
gp::Frame FrameWith(const Grid& code, uint32_t width, uint32_t height, int left, int top, int scale) {
    gp::Frame frame;
    frame.width = width;
    frame.height = height;
    frame.format = gp::PixelFormat::YUY2;
    frame.pixels.assign(gp::FrameByteSize(frame.format, width, height), 128);  // grey, neutral colour
    const int quiet = 4 * scale, side = kSize * scale + 2 * quiet;
    for (int y = 0; y < side; y++) {
        for (int x = 0; x < side; x++) {
            const int mx = (x - quiet) / scale, my = (y - quiet) / scale;
            const bool inside = x >= quiet && y >= quiet && mx < kSize && my < kSize;
            const uint8_t luma = inside && code[my][mx] ? 16 : 235;
            frame.pixels[(static_cast<size_t>(top + y) * width + left + x) * 2] = luma;
        }
    }
    return frame;
}

}  // namespace

TEST_CASE("LumaOf takes Y from YUY2 and the Y plane of NV12") {
    gp::Frame yuy2;
    yuy2.width = 2;
    yuy2.height = 1;
    yuy2.format = gp::PixelFormat::YUY2;
    yuy2.pixels = {10, 128, 20, 129};
    CHECK(gp::LumaOf(yuy2) == std::vector<uint8_t>{10, 20});

    gp::Frame nv12;
    nv12.width = 2;
    nv12.height = 2;
    nv12.format = gp::PixelFormat::NV12;
    nv12.pixels = {1, 2, 3, 4, 128, 128};
    CHECK(gp::LumaOf(nv12) == std::vector<uint8_t>{1, 2, 3, 4});

    nv12.pixels.resize(3);  // damaged: nothing rather than a read past the end
    CHECK(gp::LumaOf(nv12).empty());
}

TEST_CASE("A QR code in the Feed is read, wherever and however big it is") {
    const std::string url = "https://ex.com/ab";
    const Grid code = EncodeQr(url);
    for (const auto [left, top, scale] : {std::array{20, 30, 4}, std::array{700, 400, 10}, std::array{1500, 800, 6}}) {
        CAPTURE(left);
        const gp::Frame frame = FrameWith(code, 1920, 1080, left, top, scale);
        const std::vector<std::string> texts = gp::FindQrTexts(frame);
        REQUIRE(texts.size() == 1);
        CHECK(texts[0] == url);
        CHECK(gp::LinkIn(texts[0]) == url);
    }
}

TEST_CASE("No QR code: nothing found") {
    gp::Frame frame;
    frame.width = 640;
    frame.height = 360;
    frame.format = gp::PixelFormat::NV12;
    frame.pixels.assign(gp::FrameByteSize(frame.format, 640, 360), 100);
    CHECK(gp::FindQrTexts(frame).empty());
    CHECK(gp::FindQrTexts(nullptr, 0, 0).empty());
}

TEST_CASE("LinkIn opens only http and https links") {
    CHECK(gp::LinkIn("https://www.nintendo.com/x?y=1") == std::string("https://www.nintendo.com/x?y=1"));
    CHECK(gp::LinkIn("  HTTP://Example.com/A \r\n") == std::string("HTTP://Example.com/A"));
    CHECK_FALSE(gp::LinkIn("https://"));
    CHECK_FALSE(gp::LinkIn("hello world"));
    CHECK_FALSE(gp::LinkIn("www.example.com"));
    CHECK_FALSE(gp::LinkIn("file:///C:/Windows/System32/cmd.exe"));
    CHECK_FALSE(gp::LinkIn("javascript:alert(1)"));
    CHECK_FALSE(gp::LinkIn("https://a.com/x y"));
    CHECK_FALSE(gp::LinkIn(std::string("https://a.com/\x01", 15)));
    CHECK_FALSE(gp::LinkIn("https://a.com/" + std::string(2048, 'a')));
}
