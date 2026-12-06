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

Grid Mirrored(const Grid& code) {
    Grid mirrored{};
    for (int y = 0; y < kSize; y++)
        for (int x = 0; x < kSize; x++) mirrored[y][x] = code[x][y];  // across the main diagonal
    return mirrored;
}

// A mid-grey frame of this format.
gp::Frame GreyFrame(gp::PixelFormat format, uint32_t width, uint32_t height) {
    gp::Frame frame;
    frame.width = width;
    frame.height = height;
    frame.format = format;
    frame.pixels.assign(gp::FrameByteSize(format, width, height), 128);  // grey, neutral colour
    return frame;
}

// Draws the code at (left, top), `scale` pixels a module, with a white quiet
// zone of four modules, limited-range black and white.
void Draw(gp::Frame& frame, const Grid& code, int left, int top, int scale) {
    const int quiet = 4 * scale, side = kSize * scale + 2 * quiet;
    const size_t step = frame.format == gp::PixelFormat::YUY2 ? 2 : 1;
    for (int y = 0; y < side; y++) {
        for (int x = 0; x < side; x++) {
            const int mx = (x - quiet) / scale, my = (y - quiet) / scale;
            const bool inside = x >= quiet && y >= quiet && mx < kSize && my < kSize;
            const uint8_t luma = inside && code[my][mx] ? 16 : 235;
            frame.pixels[(static_cast<size_t>(top + y) * frame.width + left + x) * step] = luma;
        }
    }
}

gp::Frame FrameWith(const Grid& code, uint32_t width, uint32_t height, int left, int top, int scale) {
    gp::Frame frame = GreyFrame(gp::PixelFormat::YUY2, width, height);
    Draw(frame, code, left, top, scale);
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

TEST_CASE("A QR code in the Feed is read, wherever and however big it is, with its corners") {
    const std::string url = "https://ex.com/ab";
    const Grid code = EncodeQr(url);
    for (const auto [left, top, scale] : {std::array{20, 30, 4}, std::array{700, 400, 10}, std::array{1500, 800, 6}}) {
        CAPTURE(left);
        const gp::Frame frame = FrameWith(code, 1920, 1080, left, top, scale);
        const std::vector<gp::FoundQr> codes = gp::FindQrCodes(frame);
        REQUIRE(codes.size() == 1);
        CHECK(codes[0].text == url);
        CHECK(gp::LinkIn(codes[0].text) == url);
        // Top left corner, as fractions of the picture (within a module).
        const float quiet = 4.0f * scale;
        CHECK(codes[0].corners[0] == doctest::Approx((left + quiet) / 1920.0f).epsilon(0.01));
        CHECK(codes[0].corners[1] == doctest::Approx((top + quiet) / 1080.0f).epsilon(0.01));
        // Clockwise: the second corner is to the right of the first.
        CHECK(codes[0].corners[2] > codes[0].corners[0]);
    }
}

TEST_CASE("A mirrored QR code is read too") {
    const gp::Frame frame = FrameWith(Mirrored(EncodeQr("https://ex.com/m")), 640, 360, 100, 50, 6);
    const std::vector<gp::FoundQr> codes = gp::FindQrCodes(frame);
    REQUIRE(codes.size() == 1);
    CHECK(codes[0].text == "https://ex.com/m");
}

TEST_CASE("An NV12 Feed is read the same way, and two codes are both found") {
    gp::Frame frame = GreyFrame(gp::PixelFormat::NV12, 1280, 720);
    Draw(frame, EncodeQr("https://a.co/1"), 60, 60, 8);
    Draw(frame, EncodeQr("plain text"), 800, 300, 8);
    std::vector<gp::FoundQr> codes = gp::FindQrCodes(frame);
    REQUIRE(codes.size() == 2);
    std::vector<std::string> texts = {codes[0].text, codes[1].text};
    std::sort(texts.begin(), texts.end());
    CHECK(texts == std::vector<std::string>{"https://a.co/1", "plain text"});
}

TEST_CASE("No QR code, or a damaged frame: nothing found") {
    CHECK(gp::FindQrCodes(GreyFrame(gp::PixelFormat::NV12, 640, 360)).empty());
    CHECK(gp::FindQrCodes(nullptr, 0, 0).empty());
    gp::Frame shortFrame = FrameWith(EncodeQr("https://ex.com/s"), 640, 360, 100, 50, 6);
    shortFrame.pixels.resize(shortFrame.pixels.size() - 1);
    CHECK(gp::FindQrCodes(shortFrame).empty());
}

TEST_CASE("LinkIn opens only plain http and https links: what is shown is what opens") {
    CHECK(gp::LinkIn("https://www.nintendo.com/x?y=1&z=%2F#top") ==
          std::string("https://www.nintendo.com/x?y=1&z=%2F#top"));
    CHECK(gp::LinkIn("  HTTP://Example.com/A \r\n") == std::string("HTTP://Example.com/A"));
    CHECK(gp::LinkIn("https://xn--bcher-kva.example/~a_b-c.d!$'()*+,;=:@[]") ==
          std::string("https://xn--bcher-kva.example/~a_b-c.d!$'()*+,;=:@[]"));
    const std::string longest = "https://a.com/" + std::string(2048 - 14, 'a');
    CHECK(gp::LinkIn(longest) == longest);
    CHECK_FALSE(gp::LinkIn(longest + "a"));

    CHECK_FALSE(gp::LinkIn("https://"));
    CHECK_FALSE(gp::LinkIn("https://   "));
    CHECK_FALSE(gp::LinkIn("https:///path"));
    CHECK_FALSE(gp::LinkIn("hello world"));
    CHECK_FALSE(gp::LinkIn("www.example.com"));
    CHECK_FALSE(gp::LinkIn("file:///C:/Windows/System32/cmd.exe"));
    CHECK_FALSE(gp::LinkIn("javascript:alert(1)"));
    CHECK_FALSE(gp::LinkIn("https://a.com/x y"));
    CHECK_FALSE(gp::LinkIn(std::string("https://a.com/\x01", 15)));
    CHECK_FALSE(gp::LinkIn("https://a.com/\x7F"));
    // Breaking out of a browser's "%1", or a backslash read as a slash.
    for (const char* odd : {"\"", "\\", "<", ">", "^", "`", "{", "|", "}"}) {
        CAPTURE(std::string(odd));
        CHECK_FALSE(gp::LinkIn(std::string("https://evil.com") + odd + "@good.com"));
    }
    // Non-ASCII: right-to-left override (U+202E), zero-width space, a C1 control.
    CHECK_FALSE(gp::LinkIn("https://good.com/\xE2\x80\xAEmoc.live"));
    CHECK_FALSE(gp::LinkIn("https://go\xE2\x80\x8Bod.com"));
    CHECK_FALSE(gp::LinkIn("https://good.com/\xC2\x85"));
    // '%' only as %XX.
    CHECK_FALSE(gp::LinkIn("https://a.com/%"));
    CHECK_FALSE(gp::LinkIn("https://a.com/%4"));
    CHECK_FALSE(gp::LinkIn("https://a.com/%zz"));
}

TEST_CASE("QrPicker: Q marks the first code, Q again the next, Q after the last cancels") {
    gp::QrPicker picker;
    CHECK_FALSE(picker.Picking());
    CHECK_FALSE(picker.Start(0));  // none found
    CHECK_FALSE(picker.Picking());

    CHECK(picker.Start(2) == size_t{0});
    CHECK(picker.Picking());
    CHECK(picker.Next() == size_t{1});
    CHECK_FALSE(picker.Next());  // third press: cancelled
    CHECK_FALSE(picker.Picking());
    CHECK_FALSE(picker.Chosen());

    CHECK(picker.Start(1) == size_t{0});
    CHECK_FALSE(picker.Next());  // one code: the second press cancels

    CHECK(picker.Start(3) == size_t{0});
    CHECK(picker.Next() == size_t{1});
    CHECK(picker.Chosen() == size_t{1});  // the second passed: code 2 opens
    CHECK_FALSE(picker.Picking());
    CHECK_FALSE(picker.Chosen());  // once

    CHECK(picker.Start(2) == size_t{0});
    picker.Cancel();  // Esc
    CHECK_FALSE(picker.Picking());
}
