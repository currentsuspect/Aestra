// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "miniaudio.h"

#include <string>

namespace Aestra {
namespace Audio {

/// Lets a miniaudio decoder open @p path when it is an Ogg file (.ogg, .oga, .opus): Vorbis or Opus, whichever is
/// inside. Leaves @p config alone for anything else.
void addOggDecoders(ma_decoder_config& config, const std::string& path);

} // namespace Audio
} // namespace Aestra
