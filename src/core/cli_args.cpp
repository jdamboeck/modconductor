#include "core/cli_args.hpp"

#include <utility>

namespace modconductor {

CliArgs parse_cli_args(std::span<const std::string_view> args) {
  CliArgs out;
  bool help = false, version = false, options_done = false, exporting = false;
  const auto fail = [&out](std::string message) {
    if (out.error.empty()) out.error = std::move(message);
  };
  for (std::size_t i = 0; i < args.size(); ++i) {
    const std::string_view a = args[i];
    if (!options_done && a.size() > 1 && a.front() == '-') {
      if (a == "--") {
        options_done = true;
      } else if (a == "--no-recursive") {
        out.recursive = false;
      } else if (a == "--no-mpris") {
        out.mpris = false;
      } else if (a == "--help" || a == "-h") {
        help = true;
      } else if (a == "--version") {
        version = true;
      } else if (a == "--overwrite") {
        out.overwrite = true;
      } else if (a == "--export") {
        const bool has_value = i + 1 < args.size() && !args[i + 1].empty() &&
                               (args[i + 1].size() == 1 || args[i + 1].front() != '-');
        if (!has_value) {
          fail("--export needs an output file");
          continue;
        }
        if (exporting) fail("--export given twice");
        exporting = true;
        out.export_output = std::string(args[++i]);
      } else {
        fail("unknown option '" + std::string(a) + "'");
      }
      continue;
    }
    out.inputs.emplace_back(std::string(a));
  }
  out.explicit_inputs = !out.inputs.empty();
  if (exporting && out.inputs.size() != 1) fail("--export needs exactly one song");
  if (!exporting && out.overwrite) fail("--overwrite is only valid with --export");
  if (out.inputs.empty()) out.inputs.emplace_back(".");
  if ((help || version) && out.error == "--export needs exactly one song") out.error.clear();
  if (!out.error.empty()) {
    out.action = CliAction::Error;
  } else if (help) {
    out.action = CliAction::Help;
  } else if (version) {
    out.action = CliAction::Version;
  } else if (exporting) {
    out.action = CliAction::Export;
  }
  return out;
}

CliArgs parse_cli_args(int argc, const char* const* argv) {
  std::vector<std::string_view> args;
  for (int i = 1; i < argc; ++i) args.emplace_back(argv[i]);
  return parse_cli_args(std::span<const std::string_view>(args));
}

int cli_exit_code(const CliArgs& args) { return args.action == CliAction::Error ? 2 : 0; }

std::string cli_usage() {
  return "usage: modconductor [--no-recursive] [FILE|DIR]...\n"
         "       modconductor --export OUT [--overwrite] SONG\n"
         "\n"
         "Terminal tracker-module player (MOD/XM/S3M/IT...).\n"
         "Plays the modules found in the given files and directories, or in the\n"
         "current directory when none are given.\n"
         "\n"
         "  --no-recursive  do not descend into subdirectories\n"
         "  --no-mpris      do not offer media controls over D-Bus (MPRIS)\n"
         "  --export OUT    render SONG to OUT (.wav, .flac or .mp3) without playing it\n"
         "  --overwrite     with --export: replace OUT instead of writing OUT_2\n"
         "  --version       print the version and exit\n"
         "  -h, --help      print this help and exit\n"
         "  --              end of options\n";
}

std::string sanitize_utf8(std::string_view s) {
  std::string out;
  out.reserve(s.size());
  std::size_t i = 0;
  while (i < s.size()) {
    const auto b0 = static_cast<unsigned char>(s[i]);
    if (b0 < 0x80) {
      out.push_back(s[i]);
      ++i;
      continue;
    }
    std::size_t len = 0;
    char32_t cp = 0, min = 0;
    if (b0 >= 0xC2 && b0 <= 0xDF) {
      len = 2, cp = b0 & 0x1F, min = 0x80;
    } else if (b0 >= 0xE0 && b0 <= 0xEF) {
      len = 3, cp = b0 & 0x0F, min = 0x800;
    } else if (b0 >= 0xF0 && b0 <= 0xF4) {
      len = 4, cp = b0 & 0x07, min = 0x10000;
    }
    bool ok = len != 0 && i + len <= s.size();
    for (std::size_t k = 1; ok && k < len; ++k) {
      const auto b = static_cast<unsigned char>(s[i + k]);
      if ((b & 0xC0) != 0x80) {
        ok = false;
      } else {
        cp = (cp << 6) | (b & 0x3F);
      }
    }
    if (ok && (cp < min || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))) ok = false;
    if (ok) {
      out.append(s.substr(i, len));
      i += len;
    } else {
      out.push_back('?');
      ++i;  // resynchronise on the next byte
    }
  }
  return out;
}

}  // namespace modconductor
