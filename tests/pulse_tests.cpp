// Pulse panel: 1.3 stub test (passes trivially). Issue 5.2 fills it.

#include "ui/panels/pulse.hpp"
#include "support/check.hpp"

using namespace modconductor::ui;
int main() {
  PulsePanel p;
  CHECK(p.id() == modconductor::ui::PanelId::Pulse);
  return check::report();
}
