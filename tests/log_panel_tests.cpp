// Event log panel: 1.3 stub test (passes trivially). Issue 5.3 fills it.

#include "ui/panels/log.hpp"
#include "support/check.hpp"

using namespace modconductor::ui;
int main() {
  LogPanel p;
  CHECK(p.id() == modconductor::ui::PanelId::Log);
  return check::report();
}
