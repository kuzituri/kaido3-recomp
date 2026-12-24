#pragma once
// Rear licence plate of the GARAGE car (FUN_0017BA00 -> FUN_0017A720, FUN_0017C190).
//
// The game rewrites car texture bank 0 block 2 (the 128 x 64 PSMT4 picture mesh 7 uses) every frame: it memcpys the base
// plate TIM2 (image + 16-colour CLUT) and then blits the six plate glyphs from the font sheet. The inputs are the system
// save: plate type at sys 0x394C and six glyph ids at 0x394D..0x3952. They do not change in the GARAGE, so the picture is
// composed once at scene load from the disc (TOC 32 + type, TOC 21) and the save.
#include <string>

#include "formats/model_pkg.h"
#include "formats/save_data.h"
#include "formats/toc.h"

namespace plate {

// Replaces `block` (car bank 0 block 2, 128 x 64 PSMT4) by the composed plate: RGBA and the GS alpha of every texel.
bool compose(const BuildToc& toc, const IFileSource& game, const saveio::SaveData& save, modelpkg::TexBlock& block,
             std::string& err, bool flash = false);

}  // namespace plate
