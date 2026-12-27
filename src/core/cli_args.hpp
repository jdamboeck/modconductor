#pragma once

// Command-line parsing for the modconductor executable. Pure: no I/O, no
// process exit, so cli_tests can cover it.
//
//   modconductor [--no-recursive] [--no-mpris] [FILE|DIR]...
//   modconductor --export OUT [--overwrite] SONG
//   modconductor --help | -h
//   modconductor --version
//
// "--" ends option parsing; every later argument is an input, even one that
// starts with '-'. A lone "-" is an input. Any other argument starting with
// '-' is an unknown option: the action becomes Error (exit code 2).

#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace modconductor {

enum class CliAction { Run, Export, Help, Version, Error };

struct CliArgs {
  CliAction action = CliAction::Run;
  bool recursive = true;
  bool mpris = true;  // --no-mpris clears it
  // The inputs in argument order. With no inputs this holds "." (the current
  // directory), so inputs is never empty for CliAction::Run.
  std::vector<std::filesystem::path> inputs;
  // True when the inputs were given explicitly (false for the implicit ".").
  bool explicit_inputs = false;
  // CliAction::Export: inputs holds exactly the one song.
  std::filesystem::path export_output;
  bool overwrite = false;  // --overwrite: replace export_output if it exists
  std::string error;  // CliAction::Error only, e.g. "unknown option '--frobnicate'"
};

// argv without the program name.
CliArgs parse_cli_args(std::span<const std::string_view> args);
CliArgs parse_cli_args(int argc, const char* const* argv);  // skips argv[0]

// 0 for Run, Export, Help and Version, 2 for Error.
int cli_exit_code(const CliArgs& args);

// The usage text printed by --help and after an unknown option.
std::string cli_usage();

// Replaces every byte that is not part of a valid UTF-8 sequence (stray
// continuation bytes, truncated or overlong sequences, surrogates, code points
// above U+10FFFF, bytes 0xC0/0xC1/0xF5..0xFF) with '?'. Valid input is
// returned unchanged. Used before anything from a file name or module
// metadata reaches the terminal, so raw Latin-1 C1 bytes (0x80..0x9F) cannot
// act as terminal control codes.
std::string sanitize_utf8(std::string_view text);

}  // namespace modconductor
