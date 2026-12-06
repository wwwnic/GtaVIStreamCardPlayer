#include "core/qr_scan.h"

#include <cstring>
#include <memory>

#include "quirc.h"

namespace gp {

std::vector<uint8_t> LumaOf(const Frame& frame) {
    if (frame.pixels.size() < FrameByteSize(frame.format, frame.width, frame.height)) return {};
    const size_t count = static_cast<size_t>(frame.width) * frame.height;
    std::vector<uint8_t> luma(count);
    if (frame.format == PixelFormat::NV12) {
        std::memcpy(luma.data(), frame.pixels.data(), count);  // the Y plane comes first
    } else {
        for (size_t i = 0; i < count; i++) luma[i] = frame.pixels[i * 2];  // Y0 U Y1 V
    }
    return luma;
}

std::vector<FoundQr> FindQrCodes(const uint8_t* grey, int width, int height) {
    std::vector<FoundQr> found;
    if (!grey || width <= 0 || height <= 0) return found;
    const std::unique_ptr<quirc, decltype(&quirc_destroy)> q(quirc_new(), quirc_destroy);
    if (!q || quirc_resize(q.get(), width, height) < 0) return found;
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
        FoundQr qr;
        qr.text.assign(reinterpret_cast<const char*>(data->payload), static_cast<size_t>(data->payload_len));
        for (int c = 0; c < 4; c++) {
            qr.corners[c * 2] = static_cast<float>(code->corners[c].x) / static_cast<float>(width);
            qr.corners[c * 2 + 1] = static_cast<float>(code->corners[c].y) / static_cast<float>(height);
        }
        found.push_back(std::move(qr));
    }
    return found;
}

std::vector<FoundQr> FindQrCodes(const Frame& frame) {
    const std::vector<uint8_t> luma = LumaOf(frame);
    if (luma.empty()) return {};
    return FindQrCodes(luma.data(), static_cast<int>(frame.width), static_cast<int>(frame.height));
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

bool IsHex(char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }

// RFC 3986 unreserved and reserved characters ('%' is checked apart).
bool IsUrlCharacter(char c) {
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) return true;
    return std::string_view("-._~:/?#[]@!$&'()*+,;=").find(c) != std::string_view::npos;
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
    // A host: something before the path, query or fragment begins.
    if (text.size() == rest || std::string_view("/?#").find(text[rest]) != std::string_view::npos) return std::nullopt;
    for (size_t i = 0; i < text.size(); i++) {
        if (text[i] == '%') {
            if (i + 2 >= text.size() || !IsHex(text[i + 1]) || !IsHex(text[i + 2])) return std::nullopt;
            i += 2;
        } else if (!IsUrlCharacter(text[i])) {
            return std::nullopt;
        }
    }
    return std::string(text);
}

std::optional<size_t> QrPicker::Start(size_t found) {
    found_ = found;
    marked_.reset();
    if (found > 0) marked_ = 0;
    return marked_;
}

std::optional<size_t> QrPicker::Next() {
    if (!marked_) return std::nullopt;
    if (*marked_ + 1 >= found_) {
        marked_.reset();  // past the last one: cancelled
    } else {
        marked_ = *marked_ + 1;
    }
    return marked_;
}

std::optional<size_t> QrPicker::Chosen() {
    const std::optional<size_t> chosen = marked_;
    marked_.reset();
    return chosen;
}

}  // namespace gp
