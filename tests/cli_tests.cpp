// Command-line parsing (core/cli_args) and the UTF-8 sanitiser used before
// file names reach the terminal. Pure: no files, no audio.

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

#include "core/cli_args.hpp"
#include "core/library.hpp"
#include "support/check.hpp"

using namespace modconductor;
namespace fs = std::filesystem;

namespace {

CliArgs parse(std::initializer_list<std::string_view> list) {
  const std::vector<std::string_view> v(list);
  return parse_cli_args(std::span<const std::string_view>(v));
}

}  // namespace

int main() {
  // --- no arguments: the current directory, recursive ------------------------------
  {
    const CliArgs a = parse({});
    CHECK(a.action == CliAction::Run);
    CHECK(a.recursive);
    CHECK_EQ(a.inputs.size(), std::size_t{1});
    CHECK(a.inputs.front() == fs::path("."));
    CHECK(!a.explicit_inputs);
    CHECK_EQ(cli_exit_code(a), 0);
  }

  // --- --no-recursive with a file and a directory ------------------------------------
  {
    const CliArgs a = parse({"--no-recursive", "a.xm", "dir/"});
    CHECK(a.action == CliAction::Run);
    CHECK(!a.recursive);
    REQUIRE(a.inputs.size() == 2);
    CHECK(a.inputs[0] == fs::path("a.xm"));
    CHECK(a.inputs[1] == fs::path("dir/"));
    CHECK(a.explicit_inputs);
  }
  {  // options may follow inputs
    const CliArgs a = parse({"a.xm", "--no-recursive"});
    CHECK(!a.recursive);
    CHECK_EQ(a.inputs.size(), std::size_t{1});
  }

  // --- --help / -h / --version --------------------------------------------------------
  {
    CHECK(parse({"--help"}).action == CliAction::Help);
    CHECK(parse({"-h"}).action == CliAction::Help);
    CHECK(parse({"--version"}).action == CliAction::Version);
    CHECK(parse({"a.xm", "--version"}).action == CliAction::Version);
    CHECK(parse({"--version", "--help"}).action == CliAction::Help);
    CHECK_EQ(cli_exit_code(parse({"--help"})), 0);
    CHECK_EQ(cli_exit_code(parse({"--version"})), 0);
    CHECK(cli_usage().find("usage: modconductor [--no-recursive] [FILE|DIR]...") != std::string::npos);
  }

  // --- unknown options: error, exit code 2 ---------------------------------------------
  {
    const CliArgs a = parse({"--frobnicate"});
    CHECK(a.action == CliAction::Error);
    CHECK_EQ(cli_exit_code(a), 2);
    CHECK(a.error.find("--frobnicate") != std::string::npos);
    // An unknown option wins over --help and --version.
    CHECK(parse({"--help", "--frobnicate"}).action == CliAction::Error);
    CHECK(parse({"-x", "--version"}).action == CliAction::Error);
    // The first unknown option is reported.
    CHECK(parse({"--one", "--two"}).error.find("--one") != std::string::npos);
  }

  // --- "--" ends option parsing; "-" is an input ----------------------------------------
  {
    const CliArgs a = parse({"--", "--help", "-weird.mod", "--no-recursive"});
    CHECK(a.action == CliAction::Run);
    CHECK(a.recursive);
    REQUIRE(a.inputs.size() == 3);
    CHECK(a.inputs[0] == fs::path("--help"));
    CHECK(a.inputs[1] == fs::path("-weird.mod"));
    CHECK(a.inputs[2] == fs::path("--no-recursive"));
    const CliArgs b = parse({"--no-recursive", "--"});
    CHECK(!b.recursive);
    CHECK(!b.explicit_inputs);
    CHECK(b.inputs.front() == fs::path("."));
    const CliArgs c = parse({"-"});
    CHECK(c.action == CliAction::Run);
    CHECK(c.inputs.front() == fs::path("-"));
  }

  // --- --export ------------------------------------------------------------------------
  {
    const CliArgs a = parse({"--export", "out.flac", "song.xm"});
    CHECK(a.action == CliAction::Export);
    CHECK(a.export_output == fs::path("out.flac"));
    REQUIRE(a.inputs.size() == 1);
    CHECK(a.inputs[0] == fs::path("song.xm"));
    CHECK(!a.overwrite);
    CHECK_EQ(cli_exit_code(a), 0);
    const CliArgs b = parse({"song.xm", "--overwrite", "--export", "out.wav"});
    CHECK(b.action == CliAction::Export);
    CHECK(b.overwrite);
    CHECK(parse({"--export", "out.wav", "--", "-x.mod"}).action == CliAction::Export);
    CHECK(parse({"--export"}).action == CliAction::Error);
    CHECK(parse({"--export", "--overwrite", "a.mod"}).action == CliAction::Error);
    CHECK(parse({"--export", "out.wav"}).action == CliAction::Error);
    CHECK(parse({"--export", "out.wav", "a.mod", "b.mod"}).action == CliAction::Error);
    CHECK(parse({"--export", "a.wav", "--export", "b.wav", "a.mod"}).action == CliAction::Error);
    CHECK(parse({"--overwrite", "a.mod"}).action == CliAction::Error);
    CHECK(parse({"--export", "out.wav", "--help"}).action == CliAction::Help);
    CHECK(cli_usage().find("--export OUT [--overwrite] SONG") != std::string::npos);
  }

  // --- argc/argv overload skips the program name ----------------------------------------
  {
    const char* argv[] = {"modconductor", "--no-recursive", "x.it"};
    const CliArgs a = parse_cli_args(3, argv);
    CHECK(!a.recursive);
    REQUIRE(a.inputs.size() == 1);
    CHECK(a.inputs[0] == fs::path("x.it"));
  }

  // --- sanitize_utf8 ---------------------------------------------------------------------
  {
    // Valid UTF-8 is unchanged (ASCII, 2-, 3- and 4-byte sequences).
    const std::string ok = "dir/Caf\xC3\xA9 \xC2\xB7 \xE2\x94\x80 \xF0\x9F\x8E\xB5.xm";
    CHECK_EQ(sanitize_utf8(ok), ok);
    CHECK_EQ(sanitize_utf8(""), std::string());
    // Latin-1 names: raw C1 bytes and other high bytes become '?'.
    CHECK_EQ(sanitize_utf8("a\x9B" "1m\x85z"), std::string("a?1m?z"));
    CHECK_EQ(sanitize_utf8("Caf\xE9.mod"), std::string("Caf?.mod"));
    for (int b = 0x80; b <= 0x9F; ++b) {
      const std::string in = std::string("x") + static_cast<char>(b) + "y";
      CHECK_EQ(sanitize_utf8(in), std::string("x?y"));
    }
    // Truncated, overlong, surrogate and out-of-range sequences.
    CHECK_EQ(sanitize_utf8("\xC3"), std::string("?"));
    CHECK_EQ(sanitize_utf8("\xE2\x94"), std::string("??"));
    CHECK_EQ(sanitize_utf8("\xC0\xAF"), std::string("??"));
    CHECK_EQ(sanitize_utf8("\xE0\x80\xAF"), std::string("???"));
    CHECK_EQ(sanitize_utf8("\xED\xA0\x80"), std::string("???"));
    CHECK_EQ(sanitize_utf8("\xF4\x90\x80\x80"), std::string("????"));
    CHECK_EQ(sanitize_utf8("\xFF\xFE"), std::string("??"));
    // A bad lead byte does not swallow the valid sequence after it.
    CHECK_EQ(sanitize_utf8("\xC3\xC3\xA9"), std::string("?\xC3\xA9"));

    // The progress printer, fed through sanitize_utf8 as main.cpp does, never
    // writes a raw C1 byte to the terminal.
    std::string line;
    {
      char* buf = nullptr;
      std::size_t len = 0;
      std::FILE* mem = open_memstream(&buf, &len);
      REQUIRE(mem != nullptr);
      {
        ScanProgressPrinter p(mem, /*tty=*/true, 200);
        p.update(1, 1, fs::path(sanitize_utf8("/music/\x9B" "2J\x9D" "0;x\x07\xE9t\xE9.xm")));
      }
      std::fclose(mem);
      line.assign(buf, len);
      std::free(buf);
    }
    // The only non-ASCII text in the line is the middle dot (C2 B7).
    bool c1 = false;
    for (const char ch : line) {
      const auto u = static_cast<unsigned char>(ch);
      if (u >= 0x80 && u <= 0x9F) c1 = true;
    }
    CHECK(!c1);
    CHECK(line.find("/music/?2J?0;x??t?.xm") != std::string::npos);
  }

  return check::report();
}
