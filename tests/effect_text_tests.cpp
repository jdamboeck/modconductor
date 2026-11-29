// effect_text: classification and log wording (docs/design/reference/engine.js rowStart).

#include <string>

#include "core/effect_text.hpp"
#include "support/check.hpp"

using namespace modconductor;

namespace {
std::string d(FxFamily f, char fx, int param, FxMemory& m) {
  return describe(f, fx, static_cast<std::uint8_t>(param), m);
}
}  // namespace

int main() {
  const FxFamily X = FxFamily::ModXm, S = FxFamily::S3mIt;

  // The snapshot log lines.
  {
    FxMemory m;
    CHECK_EQ(d(X, '2', 0x25, m), "porta down 37");
    FxMemory m2;
    m2.porta = 0x25;
    CHECK_EQ(d(X, '2', 0x00, m2), "porta down 37");
    FxMemory m3;
    m3.vol_slide = 0x06;
    CHECK_EQ(d(X, 'A', 0x00, m3), "vol slide down 6");
    FxMemory m4;
    CHECK_EQ(d(X, '8', 0xB0, m4), "pan R 38%");
    CHECK_EQ(d(X, '8', 0x60, m4), "pan L 25%");
    CHECK_EQ(d(X, '8', 0x80, m4), "pan C 0%");
    CHECK_EQ(d(S, 'X', 0x80, m4), "pan C 0%");  // IT X80 is the centre
    CHECK_EQ(d(S, 'X', 0x40, m4), "pan L 50%");
  }

  // Other MOD/XM wording.
  {
    FxMemory m;
    CHECK_EQ(d(X, 'C', 64, m), "set vol 64");
    CHECK_EQ(d(X, 'D', 0x10, m), "pattern break");
    CHECK_EQ(d(X, 'F', 0x06, m), "speed/tempo");
    CHECK_EQ(d(X, 'F', 0x7D, m), "speed/tempo");
    CHECK_EQ(d(X, 'H', 0x10, m), "global vol slide");
    CHECK_EQ(d(X, 'E', 0x10, m), "fx E");
    CHECK_EQ(d(X, 'B', 0x01, m), "fx B");
    CHECK_EQ(d(X, '1', 0x10, m), "porta up 16");
    CHECK_EQ(d(X, 'A', 0x30, m), "vol slide up 3");
  }

  // S3M/IT letters.
  {
    FxMemory m;
    CHECK_EQ(d(S, 'D', 0x0F, m), "vol slide down 15");
    CHECK_EQ(d(S, 'D', 0x50, m), "vol slide up 5");
    CHECK_EQ(d(S, 'D', 0x3F, m), "vol slide up 3");  // fine up
    CHECK_EQ(d(S, 'D', 0xF2, m), "vol slide down 2");  // fine down
    CHECK_EQ(d(S, 'F', 0x10, m), "porta up 16");
    CHECK_EQ(d(S, 'E', 0x00, m), "porta down 16");  // shared memory
    CHECK_EQ(d(S, 'C', 0x00, m), "pattern break");
    CHECK_EQ(d(S, 'A', 0x03, m), "speed/tempo");
    CHECK_EQ(d(S, 'T', 0x80, m), "speed/tempo");
    CHECK_EQ(d(S, 'W', 0x10, m), "global vol slide");
    CHECK_EQ(d(S, 'X', 0xB0, m), "pan R 38%");
    CHECK_EQ(d(S, 'Q', 0x00, m), "fx Q");
  }

  // Memory is updated only when param != 0.
  {
    FxMemory m;
    d(X, '1', 0x12, m);
    CHECK_EQ(int(m.porta), 0x12);
    d(X, '2', 0x00, m);
    CHECK_EQ(int(m.porta), 0x12);
    d(X, '2', 0x05, m);
    CHECK_EQ(int(m.porta), 0x05);
    d(X, 'A', 0x00, m);
    CHECK_EQ(int(m.vol_slide), 0);
    d(X, 'A', 0x21, m);
    CHECK_EQ(int(m.vol_slide), 0x21);
    d(X, 'A', 0x00, m);
    CHECK_EQ(int(m.vol_slide), 0x21);
  }

  // Classification and families.
  CHECK(classify(X, '1', 1) == FxKind::PortaUp);
  CHECK(classify(X, '2', 1) == FxKind::PortaDown);
  CHECK(classify(X, 'F', 0) == FxKind::Speed);
  CHECK(classify(X, 'F', 31) == FxKind::Speed);
  CHECK(classify(X, 'F', 32) == FxKind::Tempo);
  CHECK(classify(X, 'B', 0) == FxKind::PositionJump);
  CHECK(classify(S, 'T', 0x20) == FxKind::Tempo);
  CHECK(classify(S, 'A', 6) == FxKind::Speed);
  CHECK(classify(S, 'Z', 0) == FxKind::Other);

  CHECK(family_from_type("mod") == X);
  CHECK(family_from_type("xm") == X);
  CHECK(family_from_type("s3m") == S);
  CHECK(family_from_type("it") == S);
  CHECK(family_from_type("mptm") == S);
  return check::report();
}
