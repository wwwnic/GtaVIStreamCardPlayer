// The Q key: read the QR codes shown in the Feed (a Console asking to scan
// one with a phone), let the user pick one, and find the web link in it.
// quirc (third_party/quirc, ISC) does the recognition.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/frame.h"
#include "core/video_area_text.h"

namespace gp {

// The frame's brightness, one byte per pixel, top-down (the Y of YUY2 or NV12).
std::vector<uint8_t> LumaOf(const Frame& frame);

// A QR code read in a picture: its text and its four corners (top left,
// clockwise), as fractions of the picture's width and height.
struct FoundQr {
    std::string text;
    PictureQuad corners{};
};

// Every QR code readable in this grey picture (width * height bytes), in the
// order quirc found them; mirrored codes too. Empty: none.
std::vector<FoundQr> FindQrCodes(const uint8_t* grey, int width, int height);
std::vector<FoundQr> FindQrCodes(const Frame& frame);

// The web link in a QR code's text: http:// or https:// (any case), a host,
// spaces around ignored, and inside only the characters a URL may hold
// (RFC 3986: letters, digits, -._~:/?#[]@!$&'()*+,;= and %XX). No spaces,
// quotes, backslashes, control or non-ASCII characters: what is shown is
// exactly what opens. At most 2048 characters. Anything else (plain text,
// file:, javascript:) is not a link and is never opened.
std::optional<std::string> LinkIn(std::string_view text);

// The Q key's choice among the codes found (kPickMs per step):
// the first Q scans and marks the first code; each Q within the time marks
// the next one; a Q after the last one cancels. kPickMs without a Q: the
// marked code is the one chosen.
class QrPicker {
public:
    static constexpr int kPickMs = 3000;

    bool Picking() const { return marked_.has_value(); }
    // The first Q, with the number of codes it found: the code marked now
    // (0), or nothing if none were found.
    std::optional<size_t> Start(size_t found);
    // Q again while picking: the next code marked, or nothing (cancelled).
    std::optional<size_t> Next();
    // kPickMs passed with no Q: the chosen code; picking ends.
    std::optional<size_t> Chosen();
    void Cancel() { marked_.reset(); }

private:
    size_t found_ = 0;
    std::optional<size_t> marked_;
};

}  // namespace gp
