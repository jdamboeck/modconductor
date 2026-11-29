// harmony (detectChord, block font, panel): 1.3 stub test (passes trivially). Issue 5.4 fills it.

#include "ui/harmony.hpp"
#include "ui/panels/harmony.hpp"
#include "support/check.hpp"

using namespace modconductor::ui;
int main() {
  HarmonyPanel p;
  CHECK(p.id() == modconductor::ui::PanelId::Harmony);
  return check::report();
}
