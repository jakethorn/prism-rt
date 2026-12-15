#pragma once

// The header the command line prints on standard error before a render: the
// version line, the devices, the libraries, the MDL SDK and the colour set-up,
// labels in one column and long lists wrapped under their values.

#include <prism/renderer.h>
#include <prism/version.h>

#include <string>
#include <vector>

namespace prism::cli {

// "PrismRT 1.0.0  .  b769a82  .  2026-12-03  .  RelWithDebInfo", a blank line,
// then the Devices and Libraries rows and, when it matters, a warning row about
// the MDL SDK (UTF-8, newline-terminated).
std::string BannerBuildBlock();

// The Colour rows and the blank line that ends the header.
std::string BannerColorBlock(ColorInfo const& color);

// Shortened colour names derived from the config's own: a trailing
// parenthesised note and " - " separators go ("ACES 2.0 - SDR 100 nits (Rec.709)"
// becomes "ACES 2.0 SDR 100 nits"). Names that do not match are returned as is.
std::string ShortColorName(std::string const& name);
std::string ShortDisplayName(std::string const& name);
// "studio-config-v5.0.0_aces-v2.1_ocio-v2.6" becomes "studio-config-v5.0.0 (ACES 2.1)".
std::string ShortConfigName(std::string const& name);

// Warning rows (empty when nothing needs saying): the MDL SDK did not load, is another
// version than the build was made against, or carries fixes.
std::string SdkWarningRows(MdlSdkDescription const& sdk, std::string const& builtAgainst);

// Scene extensions the CLI loads, and the image extensions OpenImageIO reads and the CLI writes.
std::vector<std::string> SceneFormats();
std::vector<std::string> ImageInputFormats();
std::vector<std::string> ImageOutputFormats();

// A row of "label  value": one entry per line, continuation lines aligned under the first value.
std::string FormatRow(std::string const& label, std::vector<std::string> const& lines);

// Writes UTF-8 text to standard error. A Windows console gets wide characters
// (any code page shows the separator); a pipe or file gets the UTF-8 bytes.
void WriteBanner(std::string const& utf8);

} // namespace prism::cli
