// Radiance Cache Depth's row (R-1854's add-on half), on the CPU: off by default everywhere, and the Light Bounce request
// sends RT_RESTIR_SHARC_DEPTH_3 only with SHaRC Radiance Cache on and the row at 3 (Path Tracing only), so a player who never
// touches it keeps today's update (the helper's half: test\tw_sharc_depth on the helper's branch). Checked in rt_scene.hpp
// (the slider's default, the Setting's default_value and its two labels, the slider into RtSettings), rt_core.hpp (the
// RtSettings default, the bit's term) and dlaa_bridge.h (128, the helper's value).
// CONTROL: each rule against a mutant (the row on by default, the bit without SHaRC) must fail.
// tests.exe <repository>: exit 0 when every check passes and every CONTROL fails.
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>

#include "src/games/twattila/dlaa_bridge.h"

namespace {

std::string ReadFile(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  std::stringstream text;
  text << file.rdbuf();
  return text.str();
}

size_t Count(std::string_view text, std::string_view what) {
  size_t count = 0;
  for (size_t at = text.find(what); at != std::string_view::npos; at = text.find(what, at + 1)) ++count;
  return count;
}

std::string Replaced(std::string text, std::string_view from, std::string_view to) {
  const size_t at = text.find(from);
  if (at != std::string::npos) text.replace(at, from.size(), to);
  return text;
}

// With SHaRC greyed (SHARC_READY false) a saved "On" of it must not leave its rows clickable: each asks it first.
constexpr std::string_view READY = ".is_enabled = [sliders, aa] { return SHARC_READY && feature_settings::Upscaling(*aa)";
constexpr std::string_view SLIDER = "float sharc_depth = 0.f;";
constexpr std::string_view INTO_SETTINGS = ".sharc_depth_3 = sliders.sharc_depth != 0.f,";
constexpr std::string_view SETTING_DEFAULT = "bool sharc_depth_3 = false;";
constexpr std::string_view BIT_TERM = "((runtime.settings.sharc && runtime.settings.sharc_depth_3) ? dlaa_bridge::RT_RESTIR_SHARC_DEPTH_3 : 0u)";
constexpr std::string_view RESTIR_PATH_ONLY = ".restir_flags = runtime.settings.path_tracing";

// The row's Setting: its key, then (before the next Setting) default 0 and the labels "2", "3".
bool SceneRules(const std::string& scene) {
  const size_t key = scene.find(".key = \"RayTracedSharcDepth\",");
  if (key == std::string::npos || Count(scene, ".key = \"RayTracedSharcDepth\",") != 1) return false;
  const size_t next = scene.find("new renodx::utils::settings::Setting{", key);
  const std::string_view row = std::string_view(scene).substr(key, next - key);
  return row.find(".default_value = 0.f,") != std::string_view::npos && row.find(".labels = {\"2\", \"3\"},") != std::string_view::npos
         && row.find("sliders->sharc != 0.f") != std::string_view::npos && Count(scene, SLIDER) == 1 && Count(scene, INTO_SETTINGS) == 1
         && Count(scene, READY) == 3;
}

bool CoreRules(const std::string& core) {
  const size_t restir = core.find(RESTIR_PATH_ONLY);
  const size_t term = core.find(BIT_TERM);
  return Count(core, SETTING_DEFAULT) == 1 && Count(core, BIT_TERM) == 1 && Count(core, "dlaa_bridge::RT_RESTIR_SHARC_DEPTH_3") == 1 && restir != std::string::npos
         && term > restir && term - restir < 600;
}

}  // namespace

int main(int argc, char** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  if (argc != 2) {
    std::printf("usage: tests.exe <repository>\n");
    return 2;
  }
  const bool bit_ok = twattila::dlaa_bridge::RT_RESTIR_SHARC_DEPTH_3 == 128u;
  std::printf("%s dlaa_bridge.h: RT_RESTIR_SHARC_DEPTH_3 = %u (the helper's 128)\n", bit_ok ? "PASS" : "FAIL", twattila::dlaa_bridge::RT_RESTIR_SHARC_DEPTH_3);
  const std::string repository = argv[1];
  const std::string scene = ReadFile(repository + "/src/games/twattila/rt_scene.hpp");
  const std::string core = ReadFile(repository + "/src/games/twattila/rt_core.hpp");
  const bool scene_ok = SceneRules(scene);
  const bool core_ok = CoreRules(core);
  std::printf("%s rt_scene.hpp: RayTracedSharcDepth defaults to 2 (0), shown with SHaRC on, into RtSettings\n", scene_ok ? "PASS" : "FAIL");
  std::printf("%s rt_core.hpp: sharc_depth_3 false by default; the bit only with SHaRC and the row, Path Tracing's restir_flags\n", core_ok ? "PASS" : "FAIL");
  std::string row_on = scene;
  if (const size_t key = row_on.find(".key = \"RayTracedSharcDepth\","); key != std::string::npos) {
    const size_t value = row_on.find(".default_value = 0.f,", key);
    if (value != std::string::npos) row_on.replace(value, 21, ".default_value = 1.f,");
  }
  const bool control_default = !SceneRules(row_on) && !SceneRules(Replaced(scene, SLIDER, "float sharc_depth = 1.f;"));
  const bool control_setting = !CoreRules(Replaced(core, SETTING_DEFAULT, "bool sharc_depth_3 = true;"));
  const bool control_bit = !CoreRules(Replaced(core, BIT_TERM, "(runtime.settings.sharc_depth_3 ? dlaa_bridge::RT_RESTIR_SHARC_DEPTH_3 : 0u)"));
  const bool control_ready = !SceneRules(Replaced(scene, READY, ".is_enabled = [sliders, aa] { return feature_settings::Upscaling(*aa)"));
  std::printf("%s CONTROL: a row clickable while SHaRC is greyed %s (must fail)\n", control_ready ? "PASS" : "FAIL", control_ready ? "fails" : "PASSES");
  const bool controls_ok = control_default && control_setting && control_bit && control_ready;
  std::printf("%s CONTROL: slider on by default %s, RtSettings on by default %s, bit without SHaRC %s (each must fail)\n", controls_ok ? "PASS" : "FAIL",
              control_default ? "fails" : "PASSES", control_setting ? "fails" : "PASSES", control_bit ? "fails" : "PASSES");
  return (bit_ok && scene_ok && core_ok && controls_ok) ? 0 : 1;
}
