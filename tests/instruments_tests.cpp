// Instruments panel: 1.3 stub test (passes trivially). Issue 4.1 fills it.

#include "ui/panels/instruments.hpp"
#include "support/check.hpp"

using namespace modconductor::ui;
int main() {
  InstrumentsPanel p;
  CHECK(p.id() == modconductor::ui::PanelId::Instruments);
  return check::report();
}
