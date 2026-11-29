// Loads a config and a stylesheet the way niri-bar does and prints every diagnostic, without
// connecting to anything:  niri-bar-check CONFIG STYLE   (exit 1 on an error, 0 otherwise)

#include <string>

#include "config/bar.hpp"
#include "eprint.hpp"
#include "file.hpp"
#include "modules/bar.hpp"
#include "style/css.hpp"

int main(int argc, char** argv) {
  using namespace nbar;
  if (argc != 3) {
    eprintln("usage: {} CONFIG STYLE", argc > 0 ? argv[0] : "niri-bar-check");
    return 2;
  }
  const auto report = [](const char* path, const config::Diagnostic& d, const char* kind) {
    eprintln("{}:{}:{}: {}: {}", path, d.line, d.column, kind, d.message);
  };
  int status = 0;
  const auto config_text = read_text(argv[1]);
  const auto style_text = read_text(argv[2]);
  if (!config_text || !style_text) {
    eprintln("cannot read {}", !config_text ? argv[1] : argv[2]);
    return 1;
  }
  std::vector<config::Diagnostic> warnings;
  if (auto cfg = config::load(*config_text, warnings); !cfg) {
    report(argv[1], cfg.error(), "error"), status = 1;
  } else if (auto bar = modules::build(*cfg, warnings); !bar) {
    report(argv[1], bar.error(), "error"), status = 1;
  }
  for (const auto& w : warnings) report(argv[1], w, "warning");
  warnings.clear();
  if (auto sheet = style::parse(*style_text, warnings); !sheet) report(argv[2], sheet.error(), "error"), status = 1;
  for (const auto& w : warnings) report(argv[2], w, "warning");
  return status;
}
