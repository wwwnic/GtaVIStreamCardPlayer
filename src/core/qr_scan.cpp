#include "core/qr_scan.h"

#include <cstring>
#include <memory>

#include "quirc.h"

namespace gp {

std::vector<uint8_t> LumaOf(const Frame& frame) {
    const size_t count = static_cast<size_t>(frame.width) * frame.height;
    std::vector<uint8_t> luma(count);
    if (frame.pixels.size() < FrameByteSize(frame.format, frame.width, frame.height)) return {};
    if (frame.format == PixelFormat::NV12) {
        std::memcpy(luma.data(), frame.pixels.data(), count);  // the Y plane comes first
    } else {
        for (size_t i = 0; i < count; i++) luma[i] = frame.pixels[i * 2];  // Y0 U Y1 V
    }
    return luma;
}

std::vector<std::string> FindQrTexts(const uint8_t* grey, int width, int height) {
    std::vector<std::string> texts;
    if (!grey || width <= 0 || height <= 0) return texts;
    const std::unique_ptr<quirc, decltype(&quirc_destroy)> q(quirc_new(), quirc_destroy);
    if (!q || quirc_resize(q.get(), width, height) < 0) return texts;
    std::memcpy(quirc_begin(q.get(), nullptr, nullptr), grey, static_cast<size_t>(width) * height);
    quirc_end(q.get());
    // Large: kept off the stack.
    auto code = std::make_unique<quirc_code>();
    auto data = std::make_unique<quirc_data>();
    const int count = quirc_count(q.get());
    for (int i = 0; i < count; i++) {
        quirc_extract(q.get(), i, code.get());
        quirc_decode_error_t error = quirc_decode(code.get(), data.get());
        if (error == QUIRC_ERROR_DATA_ECC) {  // perhaps a mirrored code
            quirc_flip(code.get());
            error = quirc_decode(code.get(), data.get());
        }
        if (error != QUIRC_SUCCESS) continue;
        texts.emplace_back(reinterpret_cast<const char*>(data->payload), static_cast<size_t>(data->payload_len));
    }
    return texts;
}

std::vector<std::string> FindQrTexts(const Frame& frame) {
    const std::vector<uint8_t> luma = LumaOf(frame);
    if (luma.empty()) return {};
    return FindQrTexts(luma.data(), static_cast<int>(frame.width), static_cast<int>(frame.height));
}

namespace {
bool StartsWithNoCase(std::string_view text, std::string_view prefix) {
    if (text.size() < prefix.size()) return false;
    for (size_t i = 0; i < prefix.size(); i++) {
        char c = text[i];
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        if (c != prefix[i]) return false;
    }
    return true;
}
}  // namespace

std::optional<std::string> LinkIn(std::string_view text) {
    const auto blank = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
    while (!text.empty() && blank(text.front())) text.remove_prefix(1);
    while (!text.empty() && blank(text.back())) text.remove_suffix(1);
    if (text.size() > 2048) return std::nullopt;
    size_t rest = 0;
    if (StartsWithNoCase(text, "https://")) {
        rest = 8;
    } else if (StartsWithNoCase(text, "http://")) {
        rest = 7;
    } else {
        return std::nullopt;
    }
    if (text.size() == rest) return std::nullopt;  // no host
    for (const char c : text) {
        const auto byte = static_cast<unsigned char>(c);
        if (byte <= 0x20 || byte == 0x7F) return std::nullopt;
    }
    return std::string(text);
}

}  // namespace gp
