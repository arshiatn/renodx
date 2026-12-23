// The add-on's writes to R.U.S.E.'s Option.ini (src/games/ruse/option_ini.hpp), no GPU: Upscaling Mode's divider for three
// displays and five modes gives the wanted size whether the game rounds the quotient or cuts it off; the file's line
// written, given back, and a value the game's menu set in between kept as the game's. argv: a folder for the file's copy.
#include <windows.h>

#include <array>
#include <cmath>
#include <cstdio>
#include <map>
#include <string>

#include "src/games/ruse/option_ini.hpp"

static std::map<std::string, std::string> config;  // ReShade.ini
extern "C" __declspec(dllexport) const char* const NAME = "R.U.S.E. Option.ini test";
extern "C" __declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
extern "C" __declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("  log: %s\n", message); }
extern "C" __declspec(dllexport) bool ReShadeGetConfigValue(void*, void*, const char* section, const char* key, char* value, size_t* size) {
  const auto found = config.find(std::string(section) + "/" + key);
  if (found == config.end()) return false;
  const size_t length = std::min(found->second.size(), *size);
  std::memcpy(value, found->second.data(), length);
  value[length] = '\0';
  *size = length;
  return true;
}
extern "C" __declspec(dllexport) void ReShadeSetConfigValue(void*, void*, const char* section, const char* key, const char* value) {
  const std::string name = std::string(section) + "/" + key;
  if (value == nullptr) {
    config.erase(name);
  } else {
    config[name] = value;
  }
}

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++failures; } } while (false)

int main(int argc, char** argv) {
  if (argc < 2) return 1;
  constexpr std::array<float, 5> SCALES = {1.f, 0.77f, 2.f / 3.f, 0.58f, 0.5f};
  for (const auto& [width, height] : {std::array<uint32_t, 2>{3840, 2160}, {2560, 1440}, {1920, 1080}}) {
    for (const float scale : SCALES) {
      const float exact = twattila::frame_history::AspectScale(width, height, scale);
      const auto wanted_width = static_cast<uint32_t>(std::lround(static_cast<float>(width) * exact));
      const auto wanted_height = static_cast<uint32_t>(std::lround(static_cast<float>(height) * exact));
      // As the game reads it: the text's float.
      const std::string text = std::format("{:g}", ruse::option_ini::RenderDivider(width, height, scale));
      const float divider = std::strtof(text.c_str(), nullptr);
      const float game_width = static_cast<float>(width) / divider;
      const float game_height = static_cast<float>(height) / divider;
      const bool right = static_cast<uint32_t>(game_width) == wanted_width && static_cast<uint32_t>(game_height) == wanted_height
                         && std::lround(game_width) == static_cast<long>(wanted_width) && std::lround(game_height) == static_cast<long>(wanted_height);
      std::printf("%ux%u at %.1f %%: MainRTDivider %s -> %.3f x %.3f, wanted %ux%u%s\n", width, height, 100.0 * scale, text.c_str(), game_width,
                  game_height, wanted_width, wanted_height, right ? "" : " WRONG");
      CHECK(right);
      CHECK(wanted_width * height == wanted_height * width);
    }
  }

  const std::filesystem::path path = std::filesystem::path(argv[1]) / "Option.ini";
  const auto write = [&](const std::string& divider) {
    std::ofstream(path, std::ios::binary) << "[video]\r\n\tMainRTDivider = 9\r\n[advanced_video]\r\n\tMainRTAA = 8.5\r\n\tMainRTDivider = " << divider
                                          << "\r\n\tShadowRTSize = 2048\r\n[sound]\r\n\tMainRTDivider = 7\r\n";
  };
  // The scene's divider alone may differ from what the game wrote.
  const auto line = [&] {
    std::ifstream file(path, std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    const std::string before = "[video]\r\n\tMainRTDivider = 9\r\n[advanced_video]\r\n\tMainRTAA = 8.5\r\n\tMainRTDivider = ";
    const std::string after = "\r\n\tShadowRTSize = 2048\r\n[sound]\r\n\tMainRTDivider = 7\r\n";
    CHECK(text.starts_with(before) && text.ends_with(after));
    return text.substr(before.size(), text.size() - before.size() - after.size());
  };
  const ruse::option_ini::GameOption option = {.option_keys = {"MainRTDivider"}, .values = {SCALES.begin(), SCALES.end()}, .scales = true};
  const auto choose = [&](int choice) { ruse::option_ini::Apply(path, option, choice, 3840, 2160); };
  write("1.414");
  choose(0);
  CHECK(line() == "1.414" && config.empty());
  choose(5);
  const std::string half = line();
  CHECK(half == std::format("{:g}", 3840.f / 1920.25f) && config.size() == 2);
  choose(5);  // the next start
  CHECK(line() == half);
  choose(3);  // another mode
  CHECK(line() != half && line() == std::format("{:g}", 3840.f / 2560.25f));
  choose(0);
  CHECK(line() == "1.414" && config.empty());
  // The game's menu in between: its value is the game's from then on.
  choose(5);
  write("1.73");
  choose(5);
  CHECK(line() == half);
  choose(0);
  CHECK(line() == "1.73" && config.empty());
  // 100 % over the menu's own.
  choose(1);
  CHECK(line() == "1" && config.size() == 2);
  choose(0);
  CHECK(line() == "1.73");
  std::printf(failures == 0 ? "PASS\n" : "%d FAILURES\n", failures);
  return failures == 0 ? 0 : 1;
}
