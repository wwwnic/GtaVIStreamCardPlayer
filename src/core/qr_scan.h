// The Q key: read a QR code shown in the Feed (a Console asking to scan one
// with a phone) and find the web link in it. quirc (third_party/quirc, ISC)
// does the recognition.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/frame.h"

namespace gp {

// The frame's brightness, one byte per pixel, top-down (the Y of YUY2 or NV12).
std::vector<uint8_t> LumaOf(const Frame& frame);

// The text of every QR code readable in this grey picture (width * height
// bytes), in the order found; mirrored codes too. Empty: none.
std::vector<std::string> FindQrTexts(const uint8_t* grey, int width, int height);
std::vector<std::string> FindQrTexts(const Frame& frame);

// The web link in a QR code's text: http:// or https:// (any case), spaces
// around ignored, no spaces or control characters inside, at most 2048
// characters. Anything else (plain text, other schemes such as file: or
// javascript:) is not a link and is never opened.
std::optional<std::string> LinkIn(std::string_view text);

}  // namespace gp
