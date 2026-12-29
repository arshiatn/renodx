/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// rt_material.hlsli's NVIDIA forms beside NVIDIA's own functions, on the GPU (nvidia.hlsl; R-2386, the design's section 9).
// C the material's conversion (Donut, and glTF's own line where Donut's copy of it lost its brackets), the game's own weight (MDL), and what the
// hybrid takes of it. Faults planted in a copy of rt_material.hlsli: those brackets out; F0 back over the metalness; the matte colour always over
// 0.96. L the texture level (RTXPT's ray cones and its limit),
// read through rt_hit_textures.hlsli's table; of maps read at another UV than the first; what a coarse level's thin alpha and
// a normal map that is not there give; and how thick a leaf is (L9, dx12_forest_ray_tracing's). S the rough shine (RTXPT's BxDF.hlsli): value, chance, directions, white furnace.
// N which normal does what (RTXPT's ShadingData.hlsli), and the side a mesh's normals lie on. Every CONTROL must be caught.
// NVIDIA room: none: C asks the conversion's own numbers. Looked at: Khronos' MetalRoughSpheresNoTextures (rooms.py balls, row nv_room_balls), RTXPT's
// convergence-test (plain).
// nvidia_tests.exe <repository> <the folder of dxcompiler.dll and dxil.dll> <RTXPT> <Donut's include folder> [leaf: L9 alone]
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <format>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "../tw_rt_neeat/gpu.hpp"

#include "../../src/games/twattila/hit_textures.h"

namespace {

using gpu::ComPtr;

int failures = 0;
void Check(bool passed, const std::string& what) {
  std::printf("%s %s\n", passed ? "PASS" : "FAIL", what.c_str());
  if (!passed) ++failures;
}

constexpr uint32_t ITEMS = 102400;  // the bars' 100,000 and more, whole groups of 64
constexpr uint32_t LEVEL_CELLS = 36;
constexpr uint32_t FURNACE_CELLS = 64 * 3;
constexpr uint32_t FURNACE_THREADS = 256;

class Runner {
 public:
  Runner(gpu::Device* device, std::string shader, std::vector<std::string> flags) : device_(device), shader_(std::move(shader)), flags_(std::move(flags)) {
    results_ = device_->Buffer(uint64_t{ITEMS} * 16 * 4);
  }

  // One entry's dispatches: `each` numbers an item.
  std::vector<float> Run(const std::string& entry, uint32_t items, uint32_t groups, uint32_t each, const std::vector<std::string>& more_flags = {}) {
    std::vector<std::string> flags = flags_;
    flags.insert(flags.end(), more_flags.begin(), more_flags.end());
    gpu::Pass pass = device_->Compile(shader_, entry, flags);
    gpu::Device::Set(&pass, "Test", "test_seed", 1222u);
    device_->Bind(&pass, {{"test_results", {.resource = results_.Get(), .elements = items * each, .stride = 4}}});
    device_->Dispatch(&pass, groups, 1, 1);
    device_->Execute();
    return device_->Read<float>(results_.Get(), size_t{items} * each);
  }

  [[nodiscard]] gpu::Device* Device() const { return device_; }
  [[nodiscard]] gpu::Pass Compile(const std::string& entry) const { return device_->Compile(shader_, entry, flags_); }
  [[nodiscard]] ID3D12Resource* Results() const { return results_.Get(); }

 private:
  gpu::Device* device_;
  std::string shader_;
  std::vector<std::string> flags_;
  ComPtr<ID3D12Resource> results_;
};

// The largest and the mean of each of an item's numbers.
struct Column {
  double largest = 0;
  double mean = 0;
};
std::vector<Column> Columns(const std::vector<float>& numbers, size_t each) {
  std::vector<Column> columns(each);
  for (size_t i = 0; i < numbers.size(); ++i) {
    Column& column = columns[i % each];
    column.largest = (std::isnan(numbers[i]) ? 1e9 : std::max(column.largest, std::abs(double{numbers[i]})));
    column.mean += numbers[i] / (double(numbers.size()) / double(each));
  }
  return columns;
}

// A copy of rt_material.hlsli in the working folder with `from`, found exactly once, replaced; its own includes still the repository's.
std::string Planted(const std::string& root, const std::string& name, const std::string& from, const std::string& to) {
  std::string folder = root + "/src/games/twattila/dlaa_helper/";
  std::ranges::replace(folder, '\\', '/');
  std::ifstream stream(folder + "rt_material.hlsli", std::ios::binary);
  std::string text((std::istreambuf_iterator<char>(stream)), {});
  const size_t at = text.find(from);
  if (at == std::string::npos || text.find(from, at + 1) != std::string::npos) gpu::Fail(std::format("fault {}: its text is not once in rt_material.hlsli", name));
  text.replace(at, from.size(), to);
  for (size_t include = 0; (include = text.find("#include \".", include)) != std::string::npos; include += folder.size()) text.insert(include + 10, folder);
  const std::string file = name + "_rt_material.hlsli";
  std::ofstream(file, std::ios::binary) << text;
  std::array<char, MAX_PATH> whole = {};
  GetFullPathNameA(file.c_str(), MAX_PATH, whole.data(), nullptr);
  std::string path = whole.data();
  std::ranges::replace(path, '\\', '/');
  return path;
}

void CheckConversion(Runner* runner, const std::string& root) {
  const auto columns = Columns(runner->Run("Convert", ITEMS, ITEMS / 64, 16), 16);
  constexpr double BAR = 1e-4;
  constexpr double BACK_BAR = 1e-3;
  Check(std::max({columns[0].largest, columns[1].largest, columns[2].largest, columns[3].largest, columns[4].largest}) <= BAR,
        std::format("C1 {} materials against Donut's two lobes and metalness and glTF's base colour: base colour {:.1e}, metalness {:.1e}, diffuse {:.1e}, F0 {:.1e}, roughness {:.1e} off at most", ITEMS,
                    columns[0].largest, columns[1].largest, columns[2].largest, columns[3].largest, columns[4].largest));
  Check(columns[5].largest <= BAR && columns[8].largest <= BAR,
        std::format("C2 the hybrid's colour is the conversion's base colour whole, the matte light the colour less the reflectance: {:.1e} off; the gilded wall {:.1e} off", columns[5].largest, columns[8].largest));
  Check(columns[9].largest > 0.05, std::format("C2 control, the gilded wall with base x (1 - metalness): {:.0f} % off", columns[9].largest * 100));
  Check(columns[6].largest > BAR, std::format("C control, the diffuse cut by 1 - max(F0) once more: {:.2f} off", columns[6].largest));
  Check(columns[7].largest > BAR, std::format("C control, no 0.04 under the metalness: {:.2f} off", columns[7].largest));
  Check(columns[10].largest == 0, std::format("C3 the share of metal of a first surface is Donut's, bit for bit: otherwise {:.0f} times", columns[10].mean * ITEMS));
  Check(columns[11].largest > 0.05, std::format("C3 control, by the matte colour without the energy taken off: {:.2f} off", columns[11].largest));
  Check(std::max(columns[12].largest, columns[13].largest) <= BACK_BAR,
        std::format("C4 {} greys of any metalness by Donut's own way to specular-gloss and back by ours: base colour {:.1e}, metalness {:.1e} off", ITEMS, columns[12].largest, columns[13].largest));
  Check(columns[14].largest <= BAR, std::format("C5 half metals with a coloured shine and a reflectance of 0.5, the one colour and the metalness, and skin's one colour: {:.1e} off", columns[14].largest));
  Check(columns[15].largest > 0.05, std::format("C5 control, by the weight 1 - the largest F0: {:.2f} off", columns[15].largest));
  struct PlantedFault {
    std::string name;
    std::string from;
    std::string to;
    std::vector<std::pair<size_t, double>> seen_by;  // the numbers that must be over their bar
  };
  const std::vector<PlantedFault> faults = {
      {"brackets_out", "(specular - MATERIAL_DIELECTRIC * (1.f - surface.metalness)) / max(", "specular - MATERIAL_DIELECTRIC * (1.f - surface.metalness) / max(", {{0, BAR}, {8, BAR}, {12, BACK_BAR}, {14, BAR}}},
      {"f0_over_the_metalness", "  surface.roughness = GlossRoughness(gloss);", "  surface.f0 = lerp(MATERIAL_DIELECTRIC, surface.base_colour, surface.metalness); surface.roughness = GlossRoughness(gloss);", {{3, BAR}, {5, BAR}}},
      {"always_over_096", "(1.f - min(max(specular.r, max(specular.g, specular.b)), MATERIAL_DIELECTRIC))", "(1.f - MATERIAL_DIELECTRIC)", {{0, BAR}, {2, BAR}, {5, BAR}}},
  };
  for (const PlantedFault& fault : faults) {
    const auto off = Columns(runner->Run("Convert", ITEMS, ITEMS / 64, 16, {"-D", "MATERIAL_FILE=\"" + Planted(root, fault.name, fault.from, fault.to) + "\""}), 16);
    std::string text;
    bool seen = true;
    for (const auto& [column, bar] : fault.seen_by) {
      seen = seen && off[column].largest > bar;
      text += std::format(" {}: {:.1e} off (bar {:.0e});", column, off[column].largest, bar);
    }
    for (size_t other = 0; other < 5; ++other) {  // the numbers it does not touch stay right
      if (std::ranges::find(fault.seen_by, other, &std::pair<size_t, double>::first) != fault.seen_by.end()) continue;
      seen = seen && off[other].largest <= BAR;
      if (off[other].largest > BAR) text += std::format(" {} too: {:.1e} off;", other, off[other].largest);
    }
    Check(seen, std::format("C fault {}, seen in the numbers{}", fault.name, text));
  }
}

// A texture whose every mip is its own number, from `first` on.
ComPtr<ID3D12Resource> NumberedTexture(gpu::Device* device, uint32_t width, uint32_t height, uint32_t first, uint32_t mips) {
  const D3D12_HEAP_PROPERTIES heap = {.Type = D3D12_HEAP_TYPE_DEFAULT};
  const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D,
                                    .Width = width,
                                    .Height = height,
                                    .DepthOrArraySize = 1,
                                    .MipLevels = static_cast<UINT16>(mips),
                                    .Format = DXGI_FORMAT_R16_FLOAT,
                                    .SampleDesc = {.Count = 1},
                                    .Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET};
  ComPtr<ID3D12Resource> texture;
  if (FAILED(device->device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_RENDER_TARGET, nullptr, IID_PPV_ARGS(&texture)))) gpu::Fail("numbered texture");
  const D3D12_DESCRIPTOR_HEAP_DESC targets_desc = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV, .NumDescriptors = 1};
  ComPtr<ID3D12DescriptorHeap> targets;
  if (FAILED(device->device->CreateDescriptorHeap(&targets_desc, IID_PPV_ARGS(&targets)))) gpu::Fail("numbered texture's target");
  const D3D12_CPU_DESCRIPTOR_HANDLE target = targets->GetCPUDescriptorHandleForHeapStart();
  for (uint32_t mip = 0; mip < mips; ++mip) {
    const D3D12_RENDER_TARGET_VIEW_DESC view = {.Format = DXGI_FORMAT_R16_FLOAT, .ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D, .Texture2D = {.MipSlice = mip}};
    device->device->CreateRenderTargetView(texture.Get(), &view, target);
    const std::array<float, 4> number = {static_cast<float>(first + mip), 0, 0, 0};
    device->list->ClearRenderTargetView(target, number.data(), 0, nullptr);
  }
  const D3D12_RESOURCE_BARRIER barrier = {.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
                                          .Transition = {.pResource = texture.Get(),
                                                         .Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                                                         .StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET,
                                                         .StateAfter = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE}};
  device->list->ResourceBarrier(1, &barrier);
  device->Finish();
  return texture;
}

// A texture binding's view with all its mips (gpu.hpp's own views have one).
void BindWholeTexture(gpu::Device* device, gpu::Pass* pass, std::string_view name, ID3D12Resource* texture) {
  D3D12_CPU_DESCRIPTOR_HANDLE handle = pass->heap->GetCPUDescriptorHandleForHeapStart();
  const UINT step = device->device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
  gpu::Device::ForEachBinding(*pass, [&](const D3D12_SHADER_INPUT_BIND_DESC& bind) {
    if (bind.Type == D3D_SIT_SAMPLER || bind.Type == D3D_SIT_CBUFFER) return;
    if (name == bind.Name) {
      const D3D12_SHADER_RESOURCE_VIEW_DESC view = {.Format = DXGI_FORMAT_R16_FLOAT,
                                                    .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D,
                                                    .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
                                                    .Texture2D = {.MipLevels = UINT_MAX}};
      device->device->CreateShaderResourceView(texture, &view, handle);
    }
    handle.ptr += std::max(bind.BindCount, 1u) * step;
  });
}

void CheckLevels(Runner* runner) {
  gpu::Device* device = runner->Device();
  constexpr double BAR = 0.05;
  constexpr std::array<std::array<uint32_t, 2>, 2> SIZES = {{{2048, 2048}, {1024, 256}}};
  // A 4K picture from its own size, and from DLSS performance's.
  constexpr std::array<uint32_t, 2> DISPLAY = {3840, 2160};
  constexpr std::array<std::array<uint32_t, 2>, 2> RENDERS = {{{3840, 2160}, {1920, 1080}}};
  constexpr std::array<const char*, 6> CONTROLS = {"the held texture's size and mips", "no bias", "the finest level", "no 16 x 16 limit", "no DLSS term", "the shaded normal"};
  std::array<double, 2> worst = {};   // whole, and without the two finest mips
  std::array<double, CONTROLS.size()> caught = {};
  double highest = 0;
  double lowest = 1e9;
  gpu::Pass pass = runner->Compile("Level");
  const auto feedback = device->Buffer(uint64_t{3} * HIT_TEXTURE_FEEDBACK_LEVELS * 4);
  for (const auto& [width, height] : SIZES) {
    const auto mips = static_cast<uint32_t>(std::log2(std::max(width, height))) + 1;
    const auto whole = NumberedTexture(device, width, height, 0, mips);
    for (const uint32_t first : {0u, 2u}) {
      const auto held = NumberedTexture(device, width >> first, height >> first, first, mips - first);
      std::array<HitTextureEntry, 3> rows = {};
      rows[1] = {.descriptor = 0, .first_mip = first, .mips = mips, .size = width | (height << 16)};
      rows[2] = {.descriptor = 0, .first_mip = first, .mips = mips - first, .size = (width >> first) | ((height >> first) << 16)};
      const auto table = device->Upload(rows.data(), sizeof(rows));
      for (const auto& render : RENDERS) {
        gpu::Device::Set(&pass, "Test", "test_display", DISPLAY);
        gpu::Device::Set(&pass, "Test", "test_render", render);
        // RTXPT's Sample.cpp:2254-2257 with its SampleUI.h:238.
        const float dlss_bias = -std::log2(std::sqrt((float(DISPLAY[0]) * float(DISPLAY[1])) / float(render[0] * render[1])));
        gpu::Device::Set(&pass, "Test", "test_bias", -1.f + dlss_bias);
        device->Bind(&pass, {{"test_results", {.resource = runner->Results(), .elements = LEVEL_CELLS * 9, .stride = 4}},
                             {"hit_texture_table", {.resource = table.Get(), .elements = 3, .stride = sizeof(HitTextureEntry)}},
                             {"hit_texture_feedback", {.resource = feedback.Get(), .elements = 3 * HIT_TEXTURE_FEEDBACK_LEVELS, .stride = 4}}});
        BindWholeTexture(device, &pass, "test_texture", whole.Get());
        BindWholeTexture(device, &pass, "hit_texture_views", held.Get());
        device->Dispatch(&pass, 1, 1, 1);
        device->Execute();
        const auto numbers = device->Read<float>(runner->Results(), size_t{LEVEL_CELLS} * 9);
        for (size_t cell = 0; cell < LEVEL_CELLS; ++cell) {
          const float* row = &numbers[cell * 9];
          const double nvidia = std::max<double>(row[0], first);
          worst[first == 0 ? 0 : 1] = std::max(worst[first == 0 ? 0 : 1], std::isnan(row[1]) ? 1e9 : std::abs(row[1] - nvidia));
          highest = std::max<double>(highest, row[2]);
          lowest = std::min<double>(lowest, row[2]);
          for (size_t control = 0; control < CONTROLS.size(); ++control) {
            // (The first says nothing of a texture that is whole on the card.)
            if (control == 0 && first == 0) continue;
            caught[control] = std::max(caught[control], std::abs(row[3 + control] - nvidia));
          }
        }
      }
    }
  }
  Check(worst[0] <= BAR && highest > 12 && lowest < 0, std::format("L1 the level of {} reads against RTXPT's: {:.4f} off at most (levels asked for: {:.1f} to {:.1f})", LEVEL_CELLS * 4, worst[0], lowest, highest));
  Check(worst[1] <= BAR, std::format("L2 the same without the two finest mips: {:.4f} off at most", worst[1]));
  for (size_t control = 0; control < CONTROLS.size(); ++control) Check(caught[control] > BAR, std::format("L control, {}: {:.2f} levels off", CONTROLS[control], caught[control]));
}

void CheckScaledLevels(Runner* runner) {
  const auto columns = Columns(runner->Run("ScaledLevel", LEVEL_CELLS, 1, 10), 10);
  constexpr double BAR = 0.05;
  double worst = 0;
  double least = 1e9;  // of the control's four maps that are no plain UV
  for (size_t k = 0; k < 5; ++k) worst = std::max(worst, columns[k].largest);
  for (size_t k = 1; k < 5; ++k) least = std::min(least, columns[5 + k].largest);
  Check(worst <= BAR, std::format("L4 the level of maps read at UV x 1, 4, 10, 50 and over the world: {:.4f} off RTXPT's at most", worst));
  Check(least > BAR, std::format("L4 control, one level for all maps: {:.2f} to {:.2f} levels off", least, columns[8].largest));
}

void CheckCutOut(Runner* runner) {
  const auto columns = Columns(runner->Run("CutOut", 2, 1, 2), 2);
  Check(columns[0].largest <= 1e-5, std::format("L5 a mesh and a leaf hit where their colour maps are empty at the hit's level: {:.1e} off the finest level's colour", columns[0].largest));
  Check(columns[1].largest > 1e-5, std::format("L5 control, the hit's level alone: {:.2f} off", columns[1].largest));
}

void CheckPartHole(Runner* runner) {
  const auto numbers = runner->Run("PartHole", 7, 1, 1);
  Check(*std::max_element(numbers.begin(), numbers.begin() + 4) <= 1e-5f,
        std::format("L7 a BC1 map hit where its level is part hole, 4 kinds: {:.1e} off the texel's colour over its alpha", *std::max_element(numbers.begin(), numbers.begin() + 4)));
  Check(*std::max_element(numbers.begin() + 4, numbers.end()) <= 1e-5f,
        std::format("L8 the same of a map that is not BC1, a burning cloth, a burnt map: {:.1e} off the finest level", *std::max_element(numbers.begin() + 4, numbers.end())));
}

void CheckLeafAlpha(Runner* runner) {
  const auto numbers = runner->Run("LeafAlpha", 12, 1, 2);
  float worst = 0;
  float least = 1e9f;  // of the control's plants
  for (size_t row = 0; row < 12; ++row) {
    worst = std::isnan(numbers[row * 2]) ? 1e9f : std::max(worst, numbers[row * 2]);
    if (row < 10) least = std::min(least, numbers[(row * 2) + 1]);
  }
  Check(worst <= 1e-5f, std::format("L9 a leaf's thickness on both sides of the cut-off, 5 kinds, and a branch: {:.1e} off its own level's alpha", worst));
  Check(least > 0.1f, std::format("L9 control, the alpha of the hit's colour: {:.2f} off at least", least));
}

void CheckGuards(Runner* runner) {
  const auto numbers = runner->Run("Guards", 13, 1, 1);
  constexpr float BAR = 0.25f + 1e-5f;
  const float brightest = *std::max_element(numbers.begin(), numbers.begin() + 5);
  const float darkest = *std::min_element(numbers.begin(), numbers.begin() + 5);
  const float tilted = *std::max_element(numbers.begin() + 5, numbers.end());
  Check(brightest <= BAR && darkest > 0, std::format("L6 a colour of one code over an alpha of one code, 5 kinds: {:.3f} to {:.3f} (the plain quotient is 1)", darkest, brightest));
  Check(tilted <= 1e-6f, std::format("L6 a normal map that is not on the card: {:.1e} off straight up", tilted));
}

void CheckShine(Runner* runner) {
  const auto columns = Columns(runner->Run("Shine", ITEMS, ITEMS / 64, 4), 4);
  constexpr double BAR = 1e-4;
  Check(std::max({columns[0].largest, columns[1].largest, columns[2].largest}) <= BAR && columns[3].mean > 0.5,
        std::format("S1 {} pairs against RTXPT's reflection lobe: value {:.1e}, chance {:.1e}, drawn direction {:.1e} off at most ({:.0f} % of the pairs carry light)", ITEMS, columns[0].largest,
                    columns[1].largest, columns[2].largest, columns[3].mean * 100));
  const auto numbers = runner->Run("Furnace", FURNACE_CELLS * FURNACE_THREADS, FURNACE_CELLS * FURNACE_THREADS / 64, 4);
  double worst = 0;
  double no_factor = 0;
  double other_chance = 0;
  double darkest = 1e9;
  double brightest = 0;
  for (size_t cell = 0; cell < FURNACE_CELLS; ++cell) {
    std::array<double, 4> means = {};
    for (size_t thread = 0; thread < FURNACE_THREADS; ++thread) {
      for (size_t k = 0; k < means.size(); ++k) means[k] += double{numbers[(((cell * FURNACE_THREADS) + thread) * 4) + k]} / FURNACE_THREADS;
    }
    worst = std::max(worst, std::isnan(means[0]) ? 1e9 : std::abs((means[0] / means[1]) - 1));
    no_factor = std::max(no_factor, std::abs((means[2] / means[1]) - 1));
    other_chance = std::max(other_chance, std::abs((means[3] / means[1]) - 1));
    darkest = std::min(darkest, means[1]);
    brightest = std::max(brightest, means[1]);
  }
  constexpr double FURNACE_BAR = 0.005;
  Check(worst <= FURNACE_BAR, std::format("S2 white furnace, 64 views x 3 roughnesses, 2^20 directions each: {:.4f} % off RTXPT's own ({:.3f} to {:.3f})", worst * 100, darkest, brightest));
  Check(no_factor > FURNACE_BAR, std::format("S control, without the factor for the second bounce: {:.1f} % off", no_factor * 100));
  Check(other_chance > FURNACE_BAR, std::format("S control, the bounded directions with the unbounded chance: {:.1f} % off", other_chance * 100));
}

void CheckNormals(Runner* runner) {
  const auto columns = Columns(runner->Run("Normals", ITEMS, ITEMS / 64, 6), 6);
  Check(columns[0].largest == 0 && columns[1].largest <= 1e-4 && columns[5].largest == 0 && columns[2].largest == 0 && columns[3].largest == 0,
        std::format("N1 {} hits: the face normal looks away from the ray {:.0f} times and is not RTXPT's in {:.1e}; the shading normal {:.1e} off RTXPT's; starts on the wrong side: {:.0f} "
                    "reflected, {:.0f} transmitted",
                    ITEMS, columns[0].mean * ITEMS, columns[5].largest, columns[1].largest, columns[2].mean * ITEMS, columns[3].mean * ITEMS));
  Check(columns[4].mean > 0, std::format("N control, rays that start along the shading normal: {:.1f} % on the wrong side", columns[4].mean * 100));
}

void CheckMeshNormals(Runner* runner) {
  const auto columns = Columns(runner->Run("MeshNormals", ITEMS, ITEMS / 64, 2), 2);
  // Shown without a normal map and with all corners on one side; RTXPT turns the mesh's part alone under a map (not tested).
  Check(columns[0].largest <= 1e-4, std::format("N2 {} hits of meshes with normals on either side of their triangles: {:.1e} off RTXPT's", ITEMS, columns[0].largest));
  Check(columns[1].largest > 1e-4, std::format("N2 control, the side by the winding alone: {:.2f} off", columns[1].largest));
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 5) return 2;
  const std::string root = argv[1];
  const ULONGLONG start = GetTickCount64();
  gpu::Device device(argv[2]);
  Runner runner(&device, root + "\\test\\tw_rt_material\\nvidia.hlsl", {"-I", std::string(argv[3]) + "\\Rtxpt\\Shaders", "-I", argv[4]});
  CheckLeafAlpha(&runner);
  if (argc == 5) {
    CheckConversion(&runner, root);
    CheckLevels(&runner);
    CheckScaledLevels(&runner);
    CheckCutOut(&runner);
    CheckPartHole(&runner);
    CheckGuards(&runner);
    CheckShine(&runner);
    CheckNormals(&runner);
    CheckMeshNormals(&runner);
  }
  std::printf("%s: %d failed; %.1f s, peak %.2f GB\n", failures == 0 ? "ALL PASS" : "FAILED", failures, double(GetTickCount64() - start) / 1000.0, tw_test::PrivateGb(true));
  return failures == 0 ? 0 : 1;
}
