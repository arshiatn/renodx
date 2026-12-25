// Radiance Cache Depth 3 off = today's SHaRC update (R-1854), on the CPU. The helper makes the depth-3 update and its
// ReGIR twin only on the first Light Bounce request that asks (rt_restir_flags RT_RESTIR_SHARC_DEPTH_3); without the bit
// it dispatches the update made at start from build.ps1's unchanged depth-2 build. Checked:
// - dlaa_bridge.h: RT_RESTIR_SHARC_DEPTH_3 is one bit, apart from every other RT_RESTIR_* and path guiding's kept 8.
// - rt_d3d12.hpp: the start's SHaRC pipelines hold today's update and no depth-3 build; the depth-3 builds are made only
//   inside the asked-and-untried block; the dispatch picks them only with sharc_depth_3, which needs the bit; the twin
//   is made only beside today's twin, dispatched with torch light, and its first dispatch is said once.
// - build.ps1: today's update and its ReGIR twin still built at SHARC_PROPAGATION_DEPTH=2.
// - With two helper build folders (base, new): rt_sharc_update.h and rt_sharc_update_regir.h byte-identical (today's DXIL).
// CONTROL: each source rule against a mutant (the bit ignored, the depth-3 update made at start, the depth-2 build
// changed, today's ReGIR twin dispatched at depth 3, the depth-3 twin made without today's) must fail.
// tests.exe <repository> [<base helper build> <new helper build>]: exit 0 when every check passes and every CONTROL fails.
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

constexpr std::string_view ASKED_BLOCK = "if (sharc_depth_asked && !sharc_depth_tried_) {";
constexpr std::string_view MAKE_DEPTH = "(dxr12_ ? MakePso(std::data(RT_SHARC_UPDATE_D3R2_OMM), std::size(RT_SHARC_UPDATE_D3R2_OMM), &sharc_update_depth_pipeline_)";
constexpr std::string_view MAKE_DEPTH_PLAIN = ": MakePso(std::data(RT_SHARC_UPDATE_D3R2), std::size(RT_SHARC_UPDATE_D3R2), &sharc_update_depth_pipeline_));";
constexpr std::string_view MAKE_DEPTH_REGIR = "(dxr12_ ? MakePso(std::data(RT_SHARC_UPDATE_D3R2_REGIR_OMM), std::size(RT_SHARC_UPDATE_D3R2_REGIR_OMM), &sharc_update_depth_regir_pipeline_)";
constexpr std::string_view MAKE_DEPTH_REGIR_PLAIN = ": MakePso(std::data(RT_SHARC_UPDATE_D3R2_REGIR), std::size(RT_SHARC_UPDATE_D3R2_REGIR), &sharc_update_depth_regir_pipeline_));";
constexpr std::string_view ASKED = "const bool sharc_depth_asked = sharc && (restir_flags & dlaa_bridge::RT_RESTIR_SHARC_DEPTH_3) != 0;";
constexpr std::string_view DEPTH_ON = "const bool sharc_depth_3 = sharc_depth_asked && sharc_update_depth_pipeline_;";
constexpr std::string_view PLAIN_PICK = "(sharc_depth_3 ? sharc_update_depth_pipeline_ : sharc_update_pipeline_)";
constexpr std::string_view REGIR_PICK = "(sharc_depth_3 ? sharc_update_depth_regir_pipeline_ : sharc_update_regir_pipeline_)";
constexpr std::string_view TWIN_PICK = "((regir && regir_update) ? regir_update : plain_update)";
constexpr std::string_view TWIN_GUARD = "if (made && sharc_update_regir_pipeline_) {";
constexpr std::string_view TWIN_SAID = "if (!sharc_depth_twin_said_ && sharc_depth_3 && regir && regir_update) {";
constexpr std::string_view START_UPDATE = "{RT_SHARC_UPDATE, RT_SHARC_UPDATE_OMM, &sharc_update_pipeline_, \"update\"},";
constexpr std::string_view BUILD_UPDATE = "@('rt_sharc_update', 'SHARC_UPDATE=1 SHARC_PROPAGATION_DEPTH=2', 'rt_sharc_update', 'RT_SHARC_UPDATE'),";
constexpr std::string_view BUILD_UPDATE_REGIR = "DxcSharc rt_sharc_update rt_sharc_update_regir RT_SHARC_UPDATE_REGIR -D SHARC_UPDATE=1 -D SHARC_PROPAGATION_DEPTH=2 @regir";

// rt_d3d12.hpp's rules: the depth-3 builds taken once each, both after the asked-and-untried block's start (Initialize only makes
// them ahead, on its compiler threads: add_query_ahead's pairs, tw_pipeline_list); the start's
// SHaRC list holds today's update; the bit decides the pick; depth 3 with torch light dispatches the depth-3 twin, made
// only where today's twin exists (else the plain depth-3 update, today's fallback), its first dispatch said once.
bool HelperRules(const std::string& host) {
  const size_t asked_block = host.find(ASKED_BLOCK);
  const size_t make_depth = host.find(MAKE_DEPTH);
  const size_t make_depth_regir = host.find(MAKE_DEPTH_REGIR);
  return Count(host, ASKED_BLOCK) == 1 && Count(host, MAKE_DEPTH) == 1 && Count(host, MAKE_DEPTH_REGIR) == 1
         && Count(host, MAKE_DEPTH_PLAIN) == 1 && Count(host, MAKE_DEPTH_REGIR_PLAIN) == 1
         && Count(host, "(RT_SHARC_UPDATE_D3R2") == 10 && Count(host, "add_query_ahead(RT_SHARC_UPDATE_D3R2") == 2
         && asked_block != std::string::npos && make_depth > asked_block && make_depth_regir > asked_block
         && Count(host, START_UPDATE) == 1 && host.find(START_UPDATE) < asked_block && Count(host, ASKED) == 1 && Count(host, DEPTH_ON) == 1
         && Count(host, PLAIN_PICK) == 1 && Count(host, REGIR_PICK) == 1 && Count(host, TWIN_PICK) == 1
         && Count(host, TWIN_GUARD) == 1 && host.find(TWIN_GUARD) > asked_block && host.find(TWIN_GUARD) < make_depth_regir
         && Count(host, TWIN_SAID) == 1 && host.find(TWIN_SAID) > host.find(TWIN_PICK);
}

bool BuildRules(const std::string& build) {
  return Count(build, BUILD_UPDATE) == 1 && Count(build, BUILD_UPDATE_REGIR) == 1;
}

}  // namespace

int main(int argc, char** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  if (argc != 2 && argc != 4) {
    std::printf("usage: tests.exe <repository> [<base helper build> <new helper build>]\n");
    return 2;
  }
  using namespace twattila::dlaa_bridge;
  constexpr uint32_t OTHERS = RT_RESTIR_COMPATIBLE | RT_RESTIR_DECORRELATE | RT_RESTIR_UNIFIED | RT_RESTIR_UNIFIED_HYBRID
                              | RT_RESTIR_HISTORY_RTXDI | RT_RESTIR_HISTORY_KAJIYA | RT_RESTIR_PT_BOUNCE | 8u;
  const bool bit_ok = RT_RESTIR_SHARC_DEPTH_3 != 0 && (RT_RESTIR_SHARC_DEPTH_3 & (RT_RESTIR_SHARC_DEPTH_3 - 1)) == 0 && (RT_RESTIR_SHARC_DEPTH_3 & OTHERS) == 0;
  std::printf("%s dlaa_bridge.h: RT_RESTIR_SHARC_DEPTH_3 = %u, one bit apart from the others (0x%X)\n", bit_ok ? "PASS" : "FAIL", RT_RESTIR_SHARC_DEPTH_3, OTHERS);

  const std::string repository = argv[1];
  const std::string host = ReadFile(repository + "/src/games/twattila/dlaa_helper/rt_d3d12.hpp");
  const std::string build = ReadFile(repository + "/src/games/twattila/dlaa_helper/build.ps1");
  const bool helper_ok = HelperRules(host);
  const bool build_ok = BuildRules(build);
  std::printf("%s rt_d3d12.hpp: start makes today's update; depth 3 taken only when asked; picked only with the bit\n", helper_ok ? "PASS" : "FAIL");
  std::printf("%s build.ps1: rt_sharc_update and its ReGIR twin still SHARC_PROPAGATION_DEPTH=2\n", build_ok ? "PASS" : "FAIL");

  const bool control_bit = !HelperRules(Replaced(host, ASKED, "const bool sharc_depth_asked = sharc;"));
  const bool control_start = !HelperRules(Replaced(host, START_UPDATE, "{RT_SHARC_UPDATE_D3R2, RT_SHARC_UPDATE_D3R2_OMM, &sharc_update_pipeline_, \"update\"},"));
  const bool control_pick = !HelperRules(Replaced(host, PLAIN_PICK, "(true ? sharc_update_depth_pipeline_ : sharc_update_pipeline_)"));
  const bool control_build = !BuildRules(Replaced(build, BUILD_UPDATE, "@('rt_sharc_update', 'SHARC_UPDATE=1 SHARC_PROPAGATION_DEPTH=3', 'rt_sharc_update', 'RT_SHARC_UPDATE'),"));
  // The review's mutants (12-15): depth 3 with torch light dispatching today's depth-2 twin; the twin made without today's.
  const bool control_twin_pick = !HelperRules(Replaced(host, TWIN_PICK, "((regir && regir_update) ? sharc_update_regir_pipeline_ : plain_update)"));
  const bool control_twin_guard = !HelperRules(Replaced(host, TWIN_GUARD, "if (made) {"));
  // 12-22: the builds without micromaps on a card that has them, whose rays must not meet them.
  const bool control_micromaps = !HelperRules(Replaced(host, MAKE_DEPTH, "(false ? MakePso(std::data(RT_SHARC_UPDATE_D3R2_OMM), std::size(RT_SHARC_UPDATE_D3R2_OMM), &sharc_update_depth_pipeline_)"));
  std::printf("%s CONTROL: the depth-3 build without micromaps on every card must fail\n", control_micromaps ? "PASS" : "FAIL");
  const bool controls_ok = control_bit && control_start && control_pick && control_build && control_twin_pick && control_twin_guard && control_micromaps;
  std::printf("%s CONTROL: bit ignored %s, depth 3 at start %s, pick forced %s, depth-2 build changed %s, today's twin picked %s, twin made without today's %s (each must fail)\n",
              controls_ok ? "PASS" : "FAIL", control_bit ? "fails" : "PASSES", control_start ? "fails" : "PASSES", control_pick ? "fails" : "PASSES",
              control_build ? "fails" : "PASSES", control_twin_pick ? "fails" : "PASSES", control_twin_guard ? "fails" : "PASSES");

  bool bytes_ok = true;
  if (argc == 4) {
    for (const char* header : {"rt_sharc_update.h", "rt_sharc_update_regir.h"}) {
      const std::string base = ReadFile(std::string(argv[2]) + "/" + header);
      const std::string made = ReadFile(std::string(argv[3]) + "/" + header);
      const bool same = !base.empty() && base == made;
      bytes_ok = bytes_ok && same;
      std::printf("%s %s: base %zu bytes, new %zu bytes, %s\n", same ? "PASS" : "FAIL", header, base.size(), made.size(), same ? "identical" : "DIFFERENT or missing");
    }
  } else {
    std::printf("(no build folders: the header bytes not compared)\n");
  }
  return (bit_ok && helper_ok && build_ok && controls_ok && bytes_ok) ? 0 : 1;
}
