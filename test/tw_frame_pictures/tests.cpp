/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Today's screen-space reflections of Attila 64 (ssr_nvidia.hpp) in a recorded whole frame (pass_dump.hpp "draws"), and the finished
// picture of it: what a change of them does to the game's own scenes, without a game start.
//   frame_pictures.exe --frame <"draws" frame> --arms <arm>[,<arm>...] [--out <folder> --name <name>]
// Exit 0: every bar holds; 1: one fails; 2: arguments, files, the device.
// NVIDIA room: none. The game's own frames are what is asked for here; the light itself is judged by tw_ssr_nvidia.
// test\tw_d3d11_replay\replay_draws.hpp makes the frame's draws again. The add-on's hooks run at the reflection pass, at the game's two
// blurs and at the fog, as addon.cpp calls them; the pass's own shader is today's build. Its constants (b13) are the recording's: the
// saved bytes are as long as today's ShaderInjectData.
// The picture is what the last draw of the frame writes: the game's back buffer with its panels, before the add-on's swap chain pass.
// Behind the pass the recording has its own bytes of what was drawn. Those of everything the pass reaches are left out: they would lay
// the recorded picture over the new one. What an upscaler writes is no draw and no copy of the recording: the pictures have none, while the
// recording's own finished picture was made from it. And the frames of 12-23 were recorded with ray-traced reflections, bound behind the
// recorder's back: the pass's light can be met by no screen-space way. So the replay is judged in two halves that are the same in both:
// the pass's second picture (the blur's step and the reflection's strength: camera, surface, occlusion), and the first blur from the
// recording's own light. The scene right before the upscaler (behind the second blur, the fog, the water and the smoke) is told, not judged:
// the torches drawn before the pass had their ray-traced shadows bound behind the recorder's back too, so it is another around them.
// The arms and their bars (apart: other bytes; at most 1 pixel in 100,000):
//   recording  the recorded shader, then the recording's own light of the pass laid in: the first blur is the recording's.
//   planted    PLANTED that light 5 % brighter in one square of 240 pixels and 10 % darker in another: the first blur must be another.
//   left_out   the row at Game, the recorded shader: the pass's second picture is the recording's.
//   game       today's shader of the pass with the row at Game: the same.
//   black      PLANTED the row at NVIDIA, the pass and its chain written black: the picture must be another.
//   ours       the row at NVIDIA: the picture.
// Every arm's finished picture is saved as it is (RGBA16F, rows without padding): ours as <out>\<name>, the others with .<arm> behind it.
// With the row at NVIDIA the frame is made twice: the haze in the reflections is the last frame's fog.
#define main replay_main
#include "../tw_d3d11_replay/replay.cpp"
#undef main

#include <DirectXPackedVector.h>

#include <set>

#include "src/games/twattila/ssr_nvidia.hpp"

#include "../no_dialogs.hpp"

extern "C" __declspec(dllexport) void ReShadeRegisterEvent(reshade::addon_event, void*) {}
extern "C" __declspec(dllexport) void ReShadeUnregisterEvent(reshade::addon_event, void*) {}

namespace frame_pictures {

namespace nv = twattila::ssr_nvidia;
namespace fog = twattila::battle_fog;
using DrawContext = action::CommandContext<action::DrawArguments>;

struct Arm {
  const char* name;
  nv::Method method = nv::Method::GAME;
  bool todays_shader = true;
  bool black = false;
  bool laid = false;  // the recording's own light of the pass
  bool planted = false;
};
constexpr std::array<Arm, 6> ARMS = {{
    {.name = "recording", .todays_shader = false, .laid = true},
    {.name = "planted", .todays_shader = false, .laid = true, .planted = true},
    {.name = "left_out", .todays_shader = false},
    {.name = "game"},
    {.name = "black", .method = nv::Method::NVIDIA, .black = true},
    {.name = "ours", .method = nv::Method::NVIDIA},
}};

static void Check(bool good, const std::string& name, const std::string& detail) {
  std::printf("%s %s: %s\n", (good ? "PASS" : "FAIL"), name.c_str(), detail.c_str());
  failures += (good ? 0 : 1);
}

// The events of the frame that the add-on's hooks are for.
struct Events {
  int pass = -1;
  std::map<int, uint32_t> blurs;  // with the game's hash of each
  int fog = -1;
};

// One of the frame's own pictures against the recording's copy of it.
struct Met {
  size_t pixels = 0;
  size_t apart = 0;
  std::vector<uint8_t> own;
};

struct Made {
  draws::Outcome outcome;
  std::map<std::string, Met> met;  // by native id: the pass's targets, the first blur's and the scene
  std::vector<uint8_t> picture;
  std::set<std::string> left_out;  // the resources whose later copies were
  std::string wrong;               // a hook that did not do its part
  double seconds = 0.0;
};

static Made Run(Frame* frame, const Events& events, const std::set<std::string>& judged, const Copy& picture, const Arm& arm) {
  const auto started = std::chrono::steady_clock::now();
  Made made;
  mock::Device mock_device;
  mock_device.native = device;
  mock::CommandList commands;
  commands.owner = &mock_device;
  commands.native = context;
  ComPtr<ID3D11PixelShader> todays_pass;
  device->CreatePixelShader(__0x47D75349.data(), __0x47D75349.size(), nullptr, todays_pass.GetAddressOf());
  const bool ours = arm.method != nv::Method::GAME;
  const auto present = [&] {
    nv::Update(arm.method, 1.f);
    fog::Update(ours, 1.f);
  };
  present();
  const int rounds = (ours ? 2 : 1);
  for (int round = 1; round <= rounds; ++round) {
    std::set<std::string> reached;  // by native id: what the pass's result has gone into
    std::function<void()> put_back;
    draws::Outcome* live = nullptr;
    const draws::Around around = {
        .before = [&](const json& event, draws::Outcome* outcome) {
          live = outcome;
          const int index = event["index"];
          if (index == events.pass) {
            if (arm.todays_shader) {
              context->PSSetShader(todays_pass.Get(), nullptr, 0);
            }
            if (nv::OnReflectionDraw(&commands, false) != ours) {
              made.wrong += " the reflection pass";
            }
            if (round == rounds && ours && !fog::LastFrames().sky) {
              made.wrong += " no haze";
            }
          } else if (const auto blur = events.blurs.find(index); blur != events.blurs.end()) {
            DrawContext command = {.cmd_list = &commands, .matched_shader_hash = blur->second};
            const auto result = nv::internal::OnBlurDraw(command);
            if ((result.finalize_callback != nullptr) != ours) {
              made.wrong += std::format(" the blur {:08X}", blur->second);
            }
            if (result.finalize_callback != nullptr) {
              put_back = [&commands, command, finalize = result.finalize_callback]() mutable { finalize(command, nullptr); };
            }
          } else if (index == events.fog) {
            DrawContext command = {.cmd_list = &commands};
            fog::internal::OnFogDraw(command);
          }
        },
        .after = [&](const json& event, draws::Outcome*) {
          const int index = event["index"];
          if (index == events.pass) {
            if (arm.black) {
              constexpr std::array<FLOAT, 4> BLACK = {0.f, 0.f, 0.f, 1.f};
              context->ClearRenderTargetView(nv::internal::runtime.game_targets[0].Get(), BLACK.data());
              for (const auto& level : nv::internal::runtime.objects.chain.level_uavs) context->ClearUnorderedAccessViewFloat(level.Get(), BLACK.data());
            }
            nv::OnReflectionDrawn(&commands, nullptr, nullptr, false);
            if (arm.laid) {
              const std::string& light = frame->copies[event["host"]["om"]["rtv"][0][1].get<size_t>()].id;
              Copy recorded = *std::ranges::find(frame->copies.rbegin(), frame->copies.rend(), light, &Copy::id);
              auto& picture_data = recorded.subresources[0];
              if (!ReadBlob(frame->folder, &picture_data) || recorded.desc["Format"] != static_cast<int>(DXGI_FORMAT_R11G11B10_FLOAT)) {
                made.wrong += " the recording's light";
              }
              for (const auto& [left, top, factor] : {std::tuple(1440u, 960u, 1.05f), std::tuple(640u, 320u, .9f)}) {
                for (UINT pixel = 0; arm.planted && pixel < 240 * 240; ++pixel) {
                  auto* const at = reinterpret_cast<DirectX::PackedVector::XMFLOAT3PK*>(&picture_data.data[(size_t{top + (pixel / 240)} * picture_data.row_bytes) + ((left + (pixel % 240)) * 4)]);
                  DirectX::PackedVector::XMStoreFloat3PK(at, DirectX::XMVectorScale(DirectX::PackedVector::XMLoadFloat3PK(at), factor));
                }
              }
              Upload(live->live.at(light).resource.Get(), recorded);
            }
          }
          if (put_back) {
            put_back();
            put_back = nullptr;
          }
          const json& host = event["host"];
          const auto id_of = [&](const json& item) { return frame->copies[item[1].get<size_t>()].id; };
          bool reads = index == events.pass;
          for (const char* stage : {"vs", "hs", "ds", "gs", "ps", "cs"}) {
            for (const auto& view : host[stage]["srv"]) reads = reads || reached.contains(id_of(view));
          }
          if (reads) {
            for (const auto& target : host["om"]["rtv"]) reached.insert(id_of(target));
            for (const auto& target : host["cs"]["uav"]) reached.insert(id_of(target));
          }
        },
        .left_out = [&](const Copy& copy) {
          if (round == rounds && reached.contains(copy.id) && judged.contains(copy.id)) {
            Subresource recorded = copy.subresources[0];
            const auto own = Read(live->live.at(copy.id).resource.Get(), copy)[0];
            if (!ReadBlob(frame->folder, &recorded) || recorded.data.size() != own.size()) {
              made.wrong += std::format(" {} can not be compared", copy.id);
            } else if (!made.met.contains(copy.id)) {
              const size_t bytes = recorded.row_bytes / recorded.width;
              Met& met = made.met[copy.id];
              met.pixels = own.size() / bytes;
              for (size_t at = 0; at < own.size(); at += bytes) met.apart += (std::memcmp(&own[at], &recorded.data[at], bytes) != 0 ? 1u : 0u);
              met.own = own;
            }
          }
          if (!reached.contains(copy.id)) return false;
          if (copy.reason != "drawn" && copy.reason != "again") {
            made.wrong += std::format(" {} is written by something else ({})", copy.id, copy.reason);
          }
          made.left_out.insert(copy.id);
          return true;
        }};
    made.outcome = draws::Replay(frame, around);
    if (const auto live = made.outcome.live.find(picture.id); round == rounds && live != made.outcome.live.end()) {
      made.picture = Read(live->second.resource.Get(), picture)[0];
    }
    made.outcome.live.clear();
    frame->host_objects.clear();  // their views hold this round's resources
    present();
  }
  nv::Update(nv::Method::GAME, 1.f);
  fog::Update(false, 1.f);
  made.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
  return made;
}

static int JudgeFrame(const std::string& folder, const std::string& arms, const fs::path& saved) {
  Frame frame;
  if (!LoadFrame(folder, &frame, true)) return 2;
  // The recorded pass (ssr01, the full-size one) is an older build of ours, so it is known by its place: right before the first blur.
  Events events;
  std::string picture_id;
  std::set<std::string> judged;
  for (const auto& event : frame.manifest["events"]) {
    if (event["name"] != "draw") continue;
    const json& host = event["host"];
    if (const int shader = host["ps"]["shader"]; shader >= 0) {  // below 0: a draw into the depth alone
      const auto& code = frame.copies[static_cast<size_t>(shader)].subresources[0].data;
      const uint32_t hash = renodx::utils::hash::ComputeCRC32(code.data(), code.size());
      if (std::ranges::find(nv::BLUR_SHADERS, hash) != nv::BLUR_SHADERS.end()) {
        events.blurs[event["index"]] = hash;
      }
    }
    if (events.blurs.size() == 2 && events.fog < 0 && event["index"].get<int>() == events.blurs.rbegin()->first + 1) {
      events.fog = event["index"];
    }
    if (!host["om"]["rtv"].empty()) {
      picture_id = frame.copies[host["om"]["rtv"][0][1].get<size_t>()].id;
    }
  }
  if (events.blurs.size() != 2 || events.blurs.begin()->second != nv::BLUR_SHADERS[0] || events.blurs.rbegin()->second != nv::BLUR_SHADERS[1]) {
    std::printf("no full-size reflection pass in %s\n", folder.c_str());
    return 2;
  }
  events.pass = events.blurs.begin()->first - 1;
  for (int index = events.pass; index <= events.blurs.rbegin()->first; ++index) {
    for (const auto& target : frame.manifest["events"][static_cast<size_t>(index)]["host"]["om"]["rtv"]) judged.insert(frame.copies[target[1].get<size_t>()].id);
  }
  const auto target_of = [&](int event, size_t slot) { return frame.copies[frame.manifest["events"][static_cast<size_t>(event)]["host"]["om"]["rtv"][slot][1].get<size_t>()].id; };
  const std::string pass_light = target_of(events.pass, 0);
  const std::string pass_factor = target_of(events.pass, 1);
  const std::string scene = target_of(events.blurs.rbegin()->first, 0);
  const auto last = std::ranges::find(frame.copies.rbegin(), frame.copies.rend(), picture_id, &Copy::id);
  Copy picture = *last;
  if (!ReadBlob(frame.folder, &picture.subresources[0])) return 2;
  const std::vector<uint8_t> recorded = std::move(picture.subresources[0].data);
  picture.subresources[0].data.clear();
  const json& pass = frame.manifest["events"][static_cast<size_t>(events.pass)];
  const auto constants = std::ranges::find_if(pass["host"]["ps"]["cb"], [](const json& item) { return item[0] == 13; });
  const size_t injected = (constants == pass["host"]["ps"]["cb"].end() ? 0 : frame.copies[(*constants)[1].get<size_t>()].subresources[0].row_bytes);
  std::printf("%s: the pass %d, the blurs %d and %d, the fog %d, the picture %s (%u x %u, format %d)\n", folder.c_str(), events.pass, events.blurs.begin()->first,
              events.blurs.rbegin()->first, events.fog, picture_id.c_str(), picture.desc["Width"].get<UINT>(), picture.desc["Height"].get<UINT>(), picture.desc["Format"].get<int>());
  Check(injected == sizeof(ShaderInjectData), "the recording's b13 is as long as today's", std::format("{} and {} bytes", injected, sizeof(ShaderInjectData)));
  Check(picture.desc["Format"] == static_cast<int>(DXGI_FORMAT_R16G16B16A16_FLOAT), "the picture is RGBA16F", picture_id);
  for (const auto& arm : ARMS) {
    if (("," + arms + ",").find(std::format(",{},", arm.name)) == std::string::npos) continue;
    const Made made = Run(&frame, events, judged, picture, arm);
    const auto& outcome = made.outcome;
    for (const auto& note : outcome.notes) std::printf("  %s\n", note.c_str());
    std::string left_out;
    for (const auto& id : made.left_out) left_out += " " + id;
    size_t pixels = 0;
    for (size_t at = 0; at + 8 <= std::min(recorded.size(), made.picture.size()); at += 8) pixels += (std::memcmp(&recorded[at], &made.picture[at], 8) != 0 ? 1u : 0u);
    std::printf("%s: %.0f s, %zu draws, %zu not bound, %zu copies compared, %zu different, %zu draws with other counts, %zu resources left out:%s\n", arm.name, made.seconds, outcome.drawn,
                outcome.refused, outcome.compared, outcome.different, outcome.count_apart, made.left_out.size(), left_out.c_str());
    for (const auto& copy : outcome.apart) std::printf("  apart: %s\n", copy.c_str());
    // The pass's light and its second picture; the first blur and the scene.
    size_t factor_apart = 0;
    size_t blur_apart = 0;
    std::string met;
    for (const auto& [id, picture_met] : made.met) {
      if (id == pass_factor) {
        factor_apart = picture_met.apart;
      } else if (id != pass_light && id != scene) {
        blur_apart = picture_met.apart;
      }
      met += std::format(" {} {}", (id == pass_light ? "light" : (id == pass_factor ? "factor" : (id == scene ? "scene" : "blur"))), picture_met.apart);
    }
    const size_t few = recorded.size() / 8 / 100000;
    Check(made.wrong.empty() && outcome.refused == 0 && made.picture.size() == recorded.size(), std::format("{}: every part did its work", arm.name), "wrong:" + made.wrong);
    if (arm.black || arm.planted) {
      Check(blur_apart > 100 * few, std::format("PLANTED {}: it shows behind the pass, pixels apart", arm.name), met);
    } else if (arm.laid) {
      Check(made.met.size() == judged.size() && blur_apart <= few, "recording: from its own light the first blur is the recording's, pixels apart", met);
    } else if (arm.method == nv::Method::GAME) {
      Check(made.met.size() == judged.size() && factor_apart <= few, std::format("{}: the pass's second picture is the recording's, pixels apart", arm.name), met);
    } else {
      std::printf("  pixels apart from the recording's:%s\n", met.c_str());
    }
    std::printf("  the finished picture: %zu of %zu pixels are not the recording's (it has its upscaler)\n", pixels, recorded.size() / 8);
    if (!saved.empty()) {
      const fs::path file = saved.string() + (std::string_view(arm.name) == "ours" ? std::string() : std::format(".{}", arm.name));
      std::ofstream(file, std::ios::binary).write(reinterpret_cast<const char*>(made.picture.data()), static_cast<std::streamsize>(made.picture.size()));
      std::printf("  saved %s\n", file.string().c_str());
      if (const auto own = made.met.find(scene); arm.laid && !arm.planted && own != made.met.end()) {
        std::ofstream(file.string() + ".scene", std::ios::binary).write(reinterpret_cast<const char*>(own->second.own.data()), static_cast<std::streamsize>(own->second.own.size()));
      }
    }
  }
  return failures;
}

}  // namespace frame_pictures

int main(int argc, char** argv) try {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  const std::vector<std::string> arguments(argv + 1, argv + argc);
  const auto option = [&](const char* name) -> std::string {
    const auto found = std::ranges::find(arguments, name);
    return (found == arguments.end() || found + 1 == arguments.end()) ? std::string() : *(found + 1);
  };
  const std::string folder = option("--frame");
  const std::string arms = option("--arms");
  if (folder.empty() || arms.empty() || option("--out").empty() != option("--name").empty()) {
    std::printf("frame_pictures.exe --frame <folder> --arms <arm>[,<arm>...] [--out <folder> --name <name>]\n");
    return 2;
  }
  constexpr D3D_FEATURE_LEVEL LEVEL = D3D_FEATURE_LEVEL_11_0;
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &LEVEL, 1, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr, context.GetAddressOf()))) {
    std::printf("no D3D11 device\n");
    return 2;
  }
  frame_pictures::nv::blur_codes = {__0xAEA114D4, __0xEAF8F13B, __0x81D33CEF};
  frame_pictures::fog::internal::runtime.code = __rt_fog_numbers;
  const int code = frame_pictures::JudgeFrame(folder, arms, (option("--out").empty() ? fs::path() : fs::path(option("--out")) / option("--name")));
  if (code == 2 && failures == 0) return 2;
  std::printf("TW FRAME PICTURES %s: %s (%d failures, %.1f GB at most)\n", arms.c_str(), (code == 0 ? "PASS" : "FAILED"), failures, tw_test::PrivateGb(true));
  return code == 0 ? 0 : 1;
} catch (const std::exception& error) {
  std::printf("FAIL %s\n", error.what());
  return 1;
}
