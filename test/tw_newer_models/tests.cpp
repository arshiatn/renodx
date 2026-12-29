// The question for NVIDIA's newer models (talesofarise_dlss/ngx_backend.hpp AskForNewerModels, R-2554) and the log's word which model runs
// (LoadedModels). NVIDIA room: none, no picture is made here. A stand-in takes the place of NVSDK_NGX_UpdateFeature: nothing goes over the
// internet, no card, no window. <repository or mirror>: the helper's own conditions are read from its text.
#include <windows.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "src/games/talesofarise_dlss/ngx_backend.hpp"

HMODULE g_module = nullptr;

namespace {

namespace dlss = talesofarise::dlss;

struct Asked {
  NVSDK_NGX_Application_Identifier_Type type;
  std::string project;
  NVSDK_NGX_EngineType engine;
  std::string version;
  NVSDK_NGX_Feature feature;
};
std::vector<Asked> asked;
NVSDK_NGX_Result answer = NVSDK_NGX_Result_Success;

NVSDK_NGX_Result NVSDK_CONV StandIn(const NVSDK_NGX_Application_Identifier* identity, const NVSDK_NGX_Feature feature) {
  asked.push_back({identity->IdentifierType, identity->v.ProjectDesc.ProjectId, identity->v.ProjectDesc.EngineType,
                   identity->v.ProjectDesc.EngineVersion, feature});
  return answer;
}

int failures = 0;
void Check(bool passed, const char* what) {
  std::printf("%s %s\n", (passed ? "PASS" : "FAIL"), what);
  failures += (passed ? 0 : 1);
}

std::string Ask(bool super_resolution = true, bool ray_reconstruction = true) {
  asked.clear();
  return dlss::AskForNewerModels(&StandIn, super_resolution, ray_reconstruction);
}

}  // namespace

int main(int argument_count, char** arguments) {
  if (argument_count < 2) return 2;
  const auto folder = dlss::ModulePath(nullptr).parent_path();
  std::array<wchar_t, MAX_PATH> system = {};
  GetSystemDirectoryW(system.data(), MAX_PATH);
  const auto any_library = std::filesystem::path(system.data()) / "version.dll";  // a file with a version, in NVIDIA's names' place
  const auto lay = [&](const std::filesystem::path& file) {
    std::filesystem::create_directories(file.parent_path());
    std::filesystem::copy_file(any_library, file, std::filesystem::copy_options::overwrite_existing);
  };
  const auto super_resolution = folder / "nvngx_dlss.dll";
  lay(super_resolution);

  // 1: which models, under which name. The names are written out here, not taken from the header under test.
  SetEnvironmentVariableW(L"RENODX_TW_TEST_NO_NEWER_MODELS", nullptr);
  Check(Ask(false, false).empty() && asked.empty(), "1a neither runs here: nothing asked, no line");
  Ask(true, false);
  Check(asked.size() == 1 && asked[0].feature == NVSDK_NGX_Feature_SuperSampling, "1b DLSS alone: one question, Super Resolution's (1)");
  std::string line = Ask();
  Check(asked.size() == 2 && asked[0].feature == NVSDK_NGX_Feature_SuperSampling && asked[1].feature == NVSDK_NGX_Feature_RayReconstruction,
        "1c both: Super Resolution's (1), then Ray Reconstruction's (13)");
  bool same_program = !asked.empty();
  for (const Asked& question : asked) {
    same_program = same_program && question.type == NVSDK_NGX_Application_Identifier_Type_Project_Id
                   && question.project == "1a688a59-20b4-48a1-9b9b-fd28bd910ec8" && question.engine == NVSDK_NGX_ENGINE_TYPE_CUSTOM
                   && question.version == "1.0";
  }
  Check(same_program, "1d by our project, a custom engine, version 1.0: what our NGX starts with");
  Check(line.find("DLSS 0x00000001, Ray Reconstruction 0x00000001") != std::string::npos, "1e the line names both answers");
  answer = NVSDK_NGX_Result_FAIL_FeatureNotFound;
  line = Ask();
  answer = NVSDK_NGX_Result_Success;
  Check(asked.size() == 2 && line.find("DLSS 0xBAD") != std::string::npos && line.find("Ray Reconstruction 0xBAD") != std::string::npos,
        "1f no answer for DLSS: Ray Reconstruction is asked all the same, both codes in the line");
  Check(line.find("failed") == std::string::npos && line.find("refused") == std::string::npos && line.find("lost") == std::string::npos,
        "1g and none of the words that tw_battle_start counts as a fault");

  // 2: the tests' switch.
  SetEnvironmentVariableW(L"RENODX_TW_TEST_NO_NEWER_MODELS", L"1");
  Check(Ask().starts_with("Test: ") && asked.empty(), "2 RENODX_TW_TEST_NO_NEWER_MODELS: nothing asked, said");
  SetEnvironmentVariableW(L"RENODX_TW_TEST_NO_NEWER_MODELS", nullptr);

  // 3: which file runs.
  const auto version = dlss::FileVersion(any_library);
  const std::string number = std::format("{}.{}.{} from ", version[0], version[1], version[2]);
  Check(dlss::LoadedModels(L"nvngx_dlss.dll", L"dlss") == "none found", "3a nothing loaded: none found");
  const auto own = LoadLibraryW(super_resolution.c_str());
  const std::string ours = dlss::LoadedModels(L"nvngx_dlss.dll", L"dlss");
  Check(own != nullptr && ours.starts_with(number) && ours.ends_with("nvngx_dlss.dll"), "3b ours: its version and place");
  FreeLibrary(own);
  const auto sent = folder / "NGX" / "models" / "dlss" / "versions" / "20318480" / "files" / "160_E658700.bin";
  lay(sent);
  const auto newer = LoadLibraryW(sent.c_str());
  const std::string theirs = dlss::LoadedModels(L"nvngx_dlss.dll", L"dlss");
  Check(newer != nullptr && theirs.starts_with(number) && theirs.ends_with("160_E658700.bin (sent by NVIDIA)"), "3c one of NVIDIA's store: said so");
  Check(dlss::LoadedModels(L"nvngx_dlssd.dll", L"dlssd") == "none found", "3d DLSS's is not told as Ray Reconstruction's");
  FreeLibrary(newer);
  const auto chosen = folder / "NGX" / "models" / "dlss_override" / "versions" / "20318480" / "files" / "160_E658700.bin";
  lay(chosen);
  const auto override_model = LoadLibraryW(chosen.c_str());
  Check(override_model != nullptr && dlss::LoadedModels(L"nvngx_dlss.dll", L"dlss").ends_with("160_E658700.bin (sent by NVIDIA)"),
        "3e one of the store's part for the NVIDIA app's override: said so");
  FreeLibrary(override_model);

  // 4: who asks and when (the sources' text): at one place, for players alone, each feature behind its own start and once, on NGX's own thread,
  // before the game's requests are let in or at an idle second.
  const auto read = [&](const char* name) {
    std::ifstream file(std::filesystem::path(arguments[1]) / "src/games/twattila/dlaa_helper" / name, std::ios::binary);
    std::string content((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    std::erase(content, '\r');
    return content;
  };
  const std::string text = read("main.cpp");
  const auto count = [&](std::string_view what) {
    size_t found = 0;
    for (size_t at = text.find(what); at != std::string::npos; at = text.find(what, at + 1)) ++found;
    return found;
  };
  const size_t begin = text.find("  const auto ask_for_models = [&] {\n");
  const std::string body = (begin == std::string::npos) ? std::string() : text.substr(begin, text.find("\n  };\n", begin) - begin);
  const auto has = [&](std::string_view what) { return body.find(what) != std::string::npos; };
  Check(count("NVSDK_NGX_UpdateFeature") == 1 && has("AskForNewerModels(&NVSDK_NGX_UpdateFeature, "), "4a the helper asks at one place");
  Check(has("{\n#if !defined(RENODX_RECORDER)\n"), "4b never in a recorder build");
  Check(has("    if (warm_whole || replayable) return;\n"), "4c never in a harness's or a capture's start");
  Check(has("((backend.Settled() && !backend.Failed()) ? twattila::dlaa_bridge::WARM_DLSS : 0u)"), "4d DLSS behind its start");
  Check(has("(reconstruction->Started() ? twattila::dlaa_bridge::WARM_RECONSTRUCTION : 0u)")
            && read("rr_d3d12.hpp").find("bool Started() const { return initialized_ && !failed_; }") != std::string::npos,
        "4e Ray Reconstruction behind its own");
  Check(has("started & ~models_asked;") && has("    models_asked |= wanted;\n"), "4f each once");
  Check(!body.empty() && !has("thread") && !has("async") && !has("log_beside"), "4g on NGX's own thread");
  Check(count("ask_for_models();") == 3 && count("    ask_for_models();\n    std::atomic_ref(shared->ready).store(twattila::dlaa_bridge::READY_WARMED") == 1
            && count("\n    warm_for_settings();\n    ask_for_models();\n  }\n") == 1
            && count("        warm_for_settings();\n        ask_for_models();\n") == 1,
        "4h before the game's requests are let in, or at an idle second; nowhere else");
  Check(read("fg_d3d12.hpp").find("if (GetEnvironmentVariableW(L\"RENODX_TW_TEST_NO_NEWER_MODELS\", nullptr, 0) == 0) {\n"
                                  "        preferences.flags |= sl::PreferenceFlags::eAllowOTA | sl::PreferenceFlags::eLoadDownloadedPlugins;")
            != std::string::npos,
        "4i a test's Streamline goes without NVIDIA's downloads too");
  Check(has("if (wanted == 0 || !hold_requests()) return;\n"), "4j a request that came first is answered first");
  const size_t hold = text.find("  const auto hold_requests = [&] {\n");
  const std::string guard = (hold == std::string::npos) ? std::string() : text.substr(hold, text.find("\n  };\n", hold) - hold);
  const size_t passed_over = guard.find("ready.exchange(twattila::dlaa_bridge::READY_WARMING)");
  const size_t waited = guard.find("if (WaitForSingleObject(request, (answered_before ? 100 : 0)) != WAIT_OBJECT_0) return true;\n");
  const size_t question = body.find("AskForNewerModels(");
  const size_t let_in = body.find("READY_WARMED");
  Check(passed_over != std::string::npos && waited != std::string::npos && passed_over < waited && question != std::string::npos
            && let_in != std::string::npos && question < let_in,
        "4k the game is passed over before the question and let in behind it");
  std::printf("%s (%d failed)\n", (failures == 0 ? "GREEN" : "RED"), failures);
  return failures == 0 ? 0 : 1;
}
