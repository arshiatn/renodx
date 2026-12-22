// On the graphics card and over the game's dumped shaders (R-2044 / R-2219; the 12-18 review's test,
// tools\tw\warp_tests\attila\vt_page_touch_1218, its bars unchanged, at 4K): the terrain virtual
// texture's page touch 0FB73442 (virtualtexture ps30_page_touch) builds its NDC from (SV_Position + c28.x) x
// cbPageTouch.g_page_touch_constants.xy (1 / its target). view_share::SetTargetSizes({"g_page_touch_constants"}) makes
// that constant a target size, so below 100% the patch divides the NDC's uv by the draw's share.
// Bars (written before any data; never loosened):
//   P0 pack: every Attila pack shader (dump_shader_twattila_pack\cso) patched with the name against without it (the
//      add-on's WHOLE_TEXTURES both times): exactly 1 shader differs, 0FB73442, its NDC sites 0 -> 1.
//   P0 CONTROL: the second arm also without WHOLE_TEXTURES: more than 1 shader differs (must fail P0). (The first control, a
//      camera variable as the target size, could not fail: it feeds this shader's NDC alone. Dropped 12-22.)
//   P0 NAME: addon.cpp gives SetTargetSizes that name; without the call (the code from before the fix) no name is
//      patched with, and P0, 3 and this bar must fail.
//   1 100%: the patch with cb12 unbound against the game's bytes: bit-equal.
//   2 100%: another depth plane changes the output (the depth counts).
//   3 50% (display W x H target, render W/2 x H/2 viewport at 0,0, the depth in its top-left, cb12 0.5): against 100%
//     (W x H target and viewport) per 50% pixel: position = its page (x, y) equals one of its 2 x 2 100% pixels'
//     (x, y) >> (mip_50 - mip_100) with mip_50 >= mip_100 ("matching pixels": the 100% pixels it covers), on >= 99%
//     of pixels; mip_50 = mip_100 + 1 on >= 95% (audit bar, part 1 alone: no LOD bias).
//   CONTROL 50%: the game's bytes against 100%: positions on < 99% (must fail bar 3's position half).
//   Sanity: >= 90% of pixels written at both scales; mip_100 >= 1 on >= 95% (no clamp at 0 hides the +1).
// Scene: depth a plane in NDC (each run's own texel centres), the inverse view-projection projective (w varies), the VT
// offset / scale / derivative scale / page size chosen so the 100% mip is about 2.7 (listed). Point-clamp sampler.
// tests.exe <the repository's root> <the game's dumped csos folder>
#include <windows.h>

#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

#include "../tw_device.hpp"
#include "src/games/twattila/view_share.hpp"

extern "C" __declspec(dllexport) bool ReShadeRegisterAddon(HMODULE, uint32_t) { return true; }
extern "C" __declspec(dllexport) void ReShadeUnregisterAddon(HMODULE) {}
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char*) {}

using Microsoft::WRL::ComPtr;

static constexpr UINT W = 3840, H = 2160;
static ComPtr<ID3D11Device> device;
static ComPtr<ID3D11DeviceContext> context;
static int failures = 0;

static std::vector<uint8_t> Load(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), {}};
}

static ComPtr<ID3D11Buffer> Constants(const std::vector<float>& values) {
  std::vector<float> padded((values.size() + 3) / 4 * 4, 0.f);
  std::memcpy(padded.data(), values.data(), values.size() * 4);
  const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(padded.size() * 4), .Usage = D3D11_USAGE_DEFAULT,
                                  .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA init = {.pSysMem = padded.data()};
  ComPtr<ID3D11Buffer> buffer;
  device->CreateBuffer(&desc, &init, &buffer);
  return buffer;
}

static void Bar(const char* what, bool ok, bool must_fail = false) {
  std::printf("  %s: %s\n", what, must_fail ? (ok ? "A CONTROL PASSED" : "fails as it must") : (ok ? "ok" : "FAIL"));
  failures += (ok != must_fail) ? 0 : 1;
}

// Patched code of `code` with `target_sizes` (empty: not patched).
static auto PatchWith(const std::vector<uint8_t>& code, const std::vector<std::string>& target_sizes, bool whole_textures = true) {
  static const std::vector<std::string> whole(twattila::view_share::WHOLE_TEXTURES.begin(), twattila::view_share::WHOLE_TEXTURES.end());
  const auto program = twattila::dxbc::Read(code);
  return twattila::view_share::internal::Patch(
      code, twattila::view_share::internal::Reflect(code, program, whole_textures ? whole : std::vector<std::string>{}, target_sizes), 0, false);
}

// The shaders whose patch differs with `names` as target sizes against none (`whole_textures` false: the second arm also
// without WHOLE_TEXTURES, CONTROL 2).
static std::vector<std::pair<std::string, int>> Changed(const std::vector<std::filesystem::path>& files, const std::vector<std::string>& names,
                                                        bool whole_textures = true) {
  std::vector<std::pair<std::string, int>> changed;
  for (const auto& file : files) {
    const auto code = Load(file.string());
    const auto before = PatchWith(code, {});
    const auto after = PatchWith(code, names, whole_textures);
    if (before.code != after.code) changed.emplace_back(file.filename().string(), static_cast<int>(after.ndc) - static_cast<int>(before.ndc));
  }
  return changed;
}

struct Page {
  int x = 0, y = 0, mip = -1;  // mip -1: not written
};

int main(int argc, char** argv) {
  if (argc < 3) {
    std::printf("tests.exe <repository root> <csos folder>\n");
    return 1;
  }
  const std::string PACK = std::string(argv[2]) + "/";
  const auto addon = Load(std::string(argv[1]) + "/src/games/twattila/addon.cpp");
  const bool named = std::string(addon.begin(), addon.end()).find("SetTargetSizes(std::array<const char*, 1>{\"g_page_touch_constants\"})") != std::string::npos;
  const std::vector<std::string> names = (named ? std::vector<std::string>{"g_page_touch_constants"} : std::vector<std::string>{});
  Bar("P0 NAME addon.cpp gives view_share the page touch's target size", named);
  // P0: the pack.
  std::vector<std::filesystem::path> files;
  for (const auto& entry : std::filesystem::directory_iterator(PACK)) {
    if (entry.path().extension() == ".cso") files.push_back(entry.path());
  }
  std::printf("pack: %zu shaders\n", files.size());
  const auto changed = Changed(files, names);
  for (const auto& [name, ndc] : changed) std::printf("  changed %s (NDC sites %+d)\n", name.c_str(), ndc);
  Bar("P0 exactly 0FB73442 changes, NDC +1",
      changed.size() == 1 && changed[0].first.starts_with("0x0FB73442.") && changed[0].second == 1);
  const auto control = Changed(files, {"g_page_touch_constants"}, false);
  std::printf("  control (second arm without WHOLE_TEXTURES): %zu shaders change\n", control.size());
  Bar("P0 CONTROL exactly one shader changes", control.size() == 1, true);

  const ComPtr<IDXGIAdapter1> adapter = tw_test::Adapter();
  if (!adapter || FAILED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context))) return 1;
  const auto code = Load(PACK + "0x0FB73442.ps_4_0.cso");
  auto patched = PatchWith(code, names);
  if (patched.code.empty()) patched.code = code;  // not patched: the game's bytes are drawn
  std::printf("0x0FB73442: patch ndc %u projected %u region %u\n", patched.ndc, patched.projected, patched.region);
  ComPtr<ID3D11PixelShader> game, ours;
  if (code.empty() || patched.code.empty() || FAILED(device->CreatePixelShader(code.data(), code.size(), nullptr, &game))
      || FAILED(device->CreatePixelShader(patched.code.data(), patched.code.size(), nullptr, &ours))) {
    std::printf("  shader not made or not patched: FAIL\n");
    return 1;
  }
  Bar("patch has 1 NDC site", patched.ndc == 1);

  const std::string vs = "float4 main(uint id : SV_VertexID) : SV_Position {\n  const float2 corner = float2((id << 1) & 2, id & 2);\n"
                         "  return float4(corner * float2(2, -2) + float2(-1, 1), 0.5, 1);\n}\n";
  ComPtr<ID3DBlob> vs_blob, errors;
  if (FAILED(D3DCompile(vs.data(), vs.size(), nullptr, nullptr, nullptr, "main", "vs_4_0", 0, 0, &vs_blob, &errors))) return 1;
  ComPtr<ID3D11VertexShader> vertex_shader;
  device->CreateVertexShader(vs_blob->GetBufferPointer(), vs_blob->GetBufferSize(), nullptr, &vertex_shader);
  ComPtr<ID3D11SamplerState> point_clamp;
  const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                           .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
                                           .MaxLOD = D3D11_FLOAT32_MAX};
  device->CreateSamplerState(&sampler_desc, &point_clamp);

  // cbTerrainVirtualTexture (cb0): c0.xy the world offset, c1.x the page size at mip 0, c1.y the LOD's derivative scale,
  // c1.w world -> VT uv. camera_VS_PS (cb1): inv_view_projection rows c21-c24, g_vpos_texel_offset c28.x 0.
  // cbPageTouch (cb2): 1 / the target, bias 0.
  const auto terrain = Constants({-50.f, -50.f, 0.f, 0.f, 1.f / 256.f, 1024.f * 30.f, 0.f, 0.01f});
  std::vector<float> camera(29 * 4, 0.f);
  const std::array<std::array<float, 4>, 4> inverse = {{{40.f, 2.f, 10.f, 5.f}, {0.f, 0.f, 1.f, 0.f}, {3.f, 30.f, 8.f, 7.f}, {0.05f, 0.03f, 0.2f, 1.f}}};
  for (int row = 0; row < 4; ++row) std::memcpy(camera.data() + (21 + row) * 4, inverse[row].data(), 16);
  const auto camera_buffer = Constants(camera);
  const auto touch = Constants({1.f / static_cast<float>(W), 1.f / static_cast<float>(H), 0.f, 0.f});
  const auto share = Constants({0.5f, 0.5f, 0.5f, 0.5f});

  // `render`: the viewport (and the depth's picture) at the target's top-left; `slope`: the depth plane's.
  const auto run = [&](ID3D11PixelShader* shader, UINT render_width, UINT render_height, bool share_bound, float slope) {
    std::vector<float> depth(size_t{W} * H, 0.f);
    for (UINT y = 0; y < H; ++y) {
      for (UINT x = 0; x < W; ++x) {
        const float ndc_x = (static_cast<float>(std::min(x, render_width - 1)) + 0.5f) / static_cast<float>(render_width) * 2.f - 1.f;
        const float ndc_y = 1.f - (static_cast<float>(std::min(y, render_height - 1)) + 0.5f) / static_cast<float>(render_height) * 2.f;
        depth[size_t{y} * W + x] = 0.4f + slope * ndc_x + 0.1f * ndc_y;
      }
    }
    const D3D11_TEXTURE2D_DESC depth_desc = {.Width = W, .Height = H, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32_FLOAT,
                                             .SampleDesc = {1, 0}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    const D3D11_SUBRESOURCE_DATA depth_init = {.pSysMem = depth.data(), .SysMemPitch = W * 4};
    ComPtr<ID3D11Texture2D> depth_texture;
    device->CreateTexture2D(&depth_desc, &depth_init, &depth_texture);
    ComPtr<ID3D11ShaderResourceView> depth_view;
    device->CreateShaderResourceView(depth_texture.Get(), nullptr, &depth_view);
    const D3D11_TEXTURE2D_DESC desc = {.Width = W, .Height = H, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                       .SampleDesc = {1, 0}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_RENDER_TARGET};
    ComPtr<ID3D11Texture2D> texture, staging;
    device->CreateTexture2D(&desc, nullptr, &texture);
    D3D11_TEXTURE2D_DESC staging_desc = desc;
    staging_desc.Usage = D3D11_USAGE_STAGING;
    staging_desc.BindFlags = 0;
    staging_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    device->CreateTexture2D(&staging_desc, nullptr, &staging);
    ComPtr<ID3D11RenderTargetView> target;
    device->CreateRenderTargetView(texture.Get(), nullptr, &target);
    const float clear[4] = {-1.f, -1.f, -1.f, -1.f};
    context->ClearRenderTargetView(target.Get(), clear);
    ID3D11Buffer* buffers[3] = {terrain.Get(), camera_buffer.Get(), touch.Get()};
    context->PSSetConstantBuffers(0, 3, buffers);
    if (share_bound) context->PSSetConstantBuffers(12, 1, share.GetAddressOf());
    context->PSSetShaderResources(0, 1, depth_view.GetAddressOf());
    context->PSSetSamplers(0, 1, point_clamp.GetAddressOf());
    context->OMSetRenderTargets(1, target.GetAddressOf(), nullptr);
    const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(render_width), .Height = static_cast<float>(render_height), .MaxDepth = 1.f};
    context->RSSetViewports(1, &viewport);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(vertex_shader.Get(), nullptr, 0);
    context->PSSetShader(shader, nullptr, 0);
    context->Draw(3, 0);
    context->CopyResource(staging.Get(), texture.Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) std::exit(1);
    std::vector<float> values(size_t{W} * H * 4);
    for (UINT y = 0; y < H; ++y) std::memcpy(values.data() + size_t{y} * W * 4, static_cast<const uint8_t*>(mapped.pData) + y * mapped.RowPitch, W * 16);
    context->Unmap(staging.Get(), 0);
    context->ClearState();
    return values;
  };
  const auto pages = [](const std::vector<float>& values, UINT width, UINT height) {
    std::vector<Page> result(size_t{width} * height);
    for (UINT y = 0; y < height; ++y) {
      for (UINT x = 0; x < width; ++x) {
        const float* texel = values.data() + (size_t{y} * W + x) * 4;
        if (texel[3] < 0.f) continue;
        const int high = static_cast<int>(std::lround(texel[2] / 0.003922f));
        result[size_t{y} * width + x] = {.x = static_cast<int>(std::lround(texel[0] / 0.003922f)) + 256 * (high % 16),
                                         .y = static_cast<int>(std::lround(texel[1] / 0.003922f)) + 256 * (high / 16),
                                         .mip = static_cast<int>(std::lround(texel[3] / 0.003922f)) - 1};
      }
    }
    return result;
  };

  const auto at100 = run(game.Get(), W, H, false, 0.15f);
  const auto pages100 = pages(at100, W, H);
  std::map<int, int> mips100;
  size_t written100 = 0, above0 = 0;
  for (const auto& page : pages100) {
    if (page.mip < 0) continue;
    ++written100;
    ++mips100[page.mip];
    above0 += page.mip >= 1 ? 1 : 0;
  }
  std::printf("100%%: %zu of %u written, mips:", written100, W * H);
  for (const auto& [mip, count] : mips100) std::printf(" %d x %d", mip, count);
  std::printf("\n");
  Bar("sanity: >= 90% written at 100%", written100 * 10 >= size_t{W} * H * 9);
  Bar("sanity: mip_100 >= 1 on >= 95%", above0 * 20 >= written100 * 19);
  Bar("1 100%, the patch (cb12 unbound) bit-equal to the game's", run(ours.Get(), W, H, false, 0.15f) == at100);
  Bar("2 100%, another depth plane changes the output", run(game.Get(), W, H, false, 0.05f) != at100);

  const auto compare = [&](const char* what, ID3D11PixelShader* shader, bool must_fail) {
    const UINT width = W / 2, height = H / 2;
    const auto pages50 = pages(run(shader, width, height, true, 0.15f), width, height);
    size_t written = 0, positions = 0, plus_one = 0;
    std::map<int, int> mips;
    for (UINT y = 0; y < height; ++y) {
      for (UINT x = 0; x < width; ++x) {
        const Page& page = pages50[size_t{y} * width + x];
        if (page.mip < 0) continue;
        ++written;
        ++mips[page.mip];
        bool position = false;
        for (UINT corner = 0; corner < 4; ++corner) {
          const Page& fine = pages100[size_t{2 * y + corner / 2} * W + 2 * x + corner % 2];
          if (fine.mip < 0 || page.mip < fine.mip) continue;
          const int shift = page.mip - fine.mip;
          position = position || ((fine.x >> shift) == page.x && (fine.y >> shift) == page.y);
        }
        const Page& first = pages100[size_t{2 * y} * W + 2 * x];
        positions += position ? 1 : 0;
        plus_one += (first.mip >= 0 && page.mip == first.mip + 1) ? 1 : 0;
      }
    }
    std::printf("%s: %zu of %u written, positions %zu (%.2f%%), mip +1 %zu (%.2f%%), mips:", what, written, width * height, positions,
                100.0 * static_cast<double>(positions) / static_cast<double>(std::max<size_t>(written, 1)), plus_one,
                100.0 * static_cast<double>(plus_one) / static_cast<double>(std::max<size_t>(written, 1)));
    for (const auto& [mip, count] : mips) std::printf(" %d x %d", mip, count);
    std::printf("\n");
    if (must_fail) {
      Bar("CONTROL positions on >= 99%", positions * 100 >= written * 99, true);
      return;
    }
    Bar("sanity: >= 90% written at 50%", written * 10 >= size_t{width} * height * 9);
    Bar("3 50%, positions on >= 99%", positions * 100 >= written * 99);
    Bar("3 50%, mip +1 on >= 95%", plus_one * 20 >= written * 19);
  };
  compare("3 50%, the patch (cb12 0.5)", ours.Get(), false);
  compare("CONTROL 50%, the game's bytes", game.Get(), true);

  std::printf(failures == 0 ? "VT PAGE TOUCH PASS\n" : "VT PAGE TOUCH: %d FAILED\n", failures);
  return failures == 0 ? 0 : 1;
}
