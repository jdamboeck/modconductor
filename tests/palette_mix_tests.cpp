#include <cstdio>
#include <string>

#include "support/check.hpp"
#include "ui/palette.hpp"
#include "ui/text_fmt.hpp"

using namespace modconductor::ui;

namespace {

std::string hexOf(Rgb c) {
  char buf[16];
  std::snprintf(buf, sizeof buf, "#%02X%02X%02X", c.r, c.g, c.b);
  return buf;
}

void testTokens() {
  CHECK_EQ(hexOf(pal::bg), std::string("#0B0C12"));
  CHECK_EQ(hexOf(pal::fg), std::string("#D6D8E4"));
  CHECK_EQ(hexOf(pal::hi), std::string("#F4F5FA"));
  CHECK_EQ(hexOf(pal::dim), std::string("#8A8FA6"));
  CHECK_EQ(hexOf(pal::faint), std::string("#3A3F58"));
  CHECK_EQ(hexOf(pal::line), std::string("#2A2E42"));
  CHECK_EQ(hexOf(pal::acc), std::string("#7FD6C2"));
  CHECK_EQ(hexOf(pal::sel), std::string("#1B1F2E"));
  CHECK_EQ(hexOf(pal::head), std::string("#12141D"));
  CHECK_EQ(hexOf(pal::fav), std::string("#E9C65C"));
  CHECK_EQ(hexOf(pal::key), std::string("#C9CCDA"));
  CHECK_EQ(hexOf(pal::blk), std::string("#232636"));

  const char* icol[9] = {"#8A8FA6", "#7FD6C2", "#EE8A72", "#B49CF0", "#67C6EE",
                         "#E9C65C", "#9FD27A", "#F07A9A", "#F0A85C"};
  for (std::size_t i = 0; i < 9; ++i) CHECK_EQ(hexOf(ICOL[i]), std::string(icol[i]));

  CHECK(insColor(1) == pal::acc);
  CHECK(insColor(9) == pal::acc);
  CHECK(insColor(0) == pal::dim);
  CHECK(insColor(-4) == pal::dim);
  CHECK(insColor(8) == ICOL[8]);
  CHECK(insColor(10) == ICOL[2]);
}

void testMix() {
  CHECK_EQ(hexOf(mix(pal::bg, pal::hi, .25)), std::string("#45464C"));
  CHECK_EQ(hexOf(mix(pal::bg, pal::acc, .25)), std::string("#283F3E"));
  CHECK_EQ(hexOf(mix(pal::bg, pal::acc, .274)), std::string("#283F3E"));  // rounds to 1/20
  CHECK_EQ(hexOf(fade(ICOL[3], .5)), std::string("#796AA2"));
  CHECK_EQ(hexOf(mix(pal::bg, pal::fg, 1 - 3 * .07)), std::string("#ADAFBA"));
  CHECK_EQ(hexOf(mix(pal::bg, ICOL[2], .11)), std::string("#22191C"));
  CHECK_EQ(hexOf(fade(pal::acc, 2)), std::string("#7FD6C2"));
  // Clamping and edge cases.
  CHECK(mix(pal::bg, pal::hi, -1) == pal::bg);
  CHECK(mix(pal::bg, pal::hi, 7) == pal::hi);
  CHECK(mix(pal::bg, pal::hi, 0.0 / 0.0) == pal::bg);
  CHECK_EQ(hexOf(fade(pal::acc, -1)), hexOf(mix(pal::bg, pal::acc, .25)));
  static_assert(mix(pal::bg, pal::hi, 1) == pal::hi);
}

void testHelpers() {
  CHECK_EQ(chanList({1, 2, 3, 13, 14, 17}), std::string("1-3,13-14,17"));
  CHECK_EQ(chanList({}), std::string(""));
  CHECK_EQ(chanList({5}), std::string("5"));
  CHECK_EQ(chanList({1, 3}), std::string("1,3"));
  CHECK_EQ(fmtTime(67.9), std::string("1:07"));
  CHECK_EQ(fmtTime(-3), std::string("0:00"));
  CHECK_EQ(fmtTime(600), std::string("10:00"));
  CHECK_EQ(fmtTime(59.99), std::string("0:59"));
  CHECK_EQ(hex2(11), std::string("0B"));
  CHECK_EQ(hex2(255), std::string("FF"));
  CHECK_EQ(hex2(256), std::string("100"));
  CHECK_EQ(hex1(11), std::string("B"));
  CHECK_EQ(pad2(5), std::string("05"));
  CHECK_EQ(pad2(12), std::string("12"));
  CHECK_EQ(pad2(123), std::string("123"));
  CHECK_EQ(clamp(5, 0, 3), 3);
  CHECK_EQ(clamp(-5, 0, 3), 0);
  CHECK_EQ(std::string(spark(.5)), std::string("▅"));
  CHECK_EQ(std::string(spark(0)), std::string("▁"));
  CHECK_EQ(std::string(spark(1)), std::string("█"));
  CHECK_EQ(std::string(spark(-1)), std::string("▁"));
  CHECK_EQ(std::string(spark(9)), std::string("█"));
  CHECK_EQ(noteName(46), std::string("A-3"));
  CHECK_EQ(noteName(1), std::string("C-0"));
  CHECK_EQ(noteName(2), std::string("C#0"));
  CHECK_EQ(noteName(0), std::string("···"));
  CHECK_EQ(noteName(97), std::string("==="));
}

}  // namespace

int main() {
  testTokens();
  testMix();
  testHelpers();
  return check::report();
}
