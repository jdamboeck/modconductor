// Stereo stage panel: 1.3 stub test (passes trivially). Issue 5.1 fills it.

#include "ui/panels/stage.hpp"
#include "support/check.hpp"

using namespace modconductor::ui;
int main() {
  StagePanel p;
  CHECK(p.id() == modconductor::ui::PanelId::Stage);
  return check::report();
}
