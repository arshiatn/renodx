// The screen-space reflections' hits (twattila/ssr_march.hlsli over ffx_sssr/ffx_sssr.h, X26) on the GPU. A camera 1.5 m
// above a ground plane, a wall 40 m away and a box, ray-traced on the CPU into the depth (its min pyramid, t10) and the
// normals; every ground pixel's mirror ray marched at a step cap of 8 (and 64, the game's default, for the numbers only).
// tests.exe <repo root>
// - AMD's valid_hit (FFX_SSSR_CONTROL_CAP_ENDED_HITS, the CONTROL): true for every ray; some rays that ran out of steps
//   get a confidence > 0 (a mid-air point taken for a hit). The control must show them.
// - Today's: no ray that ran out of steps has a confidence > 0; every other ray's confidence the control's to the bit.
// - A ray marked as one that found its hit ends where the same march with 512 steps ends.
// tests.exe <repo root> <base root>: also the byte proofs of R-088 against another tree (the change's base):
// - R1: today's march (both caps) equal to the base tree's to the bit, at 4K and at 2563 x 1441 (odd sizes, and a
//   pyramid that needs D3D's max(..., 1)).
// - R3: twattila/ssr_resolve.cs equal to the base tree's to the bit on random 4K inputs (traced, not traced, not drawn;
//   the history in and off the screen), at the whole size and a DLSS-like view of 2563 x 1441, with the Reflection
//   Denoiser on, on with a reset, and off.
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "../tw_device.hpp"

using Microsoft::WRL::ComPtr;

namespace {

// The march's step caps are the game's (steps of its own depth pyramid's texels, at the game's 4K): kept; the scene is the
// same in screen fractions (the camera's 60 degrees high), so the counts' bars scale with the pixels (x 3840 x 2160 over
// the 512 x 256 before).
constexpr UINT WIDTH = 3840;
constexpr UINT HEIGHT = 2160;
// R-088's second size (the base comparison only): odd sizes (2563 & 3: FidelityFX's unrounded halving differs from
// D3D's) and a pyramid that needs D3D's max(..., 1) (1441 >> 11 = 0), as a 1440-line or DLSS render-size depth does.
constexpr UINT ODD_WIDTH = 2563;
constexpr UINT ODD_HEIGHT = 1441;
constexpr double AREA_OVER_BEFORE = (WIDTH * HEIGHT) / (512. * 256.);  // 63.28
constexpr float TAN_HALF_Y = 0.57735027f;  // 60 degrees high
constexpr float NEAR_PLANE = 0.25f;
constexpr float FAR_PLANE = 2000.f;
constexpr float DEPTH_A = FAR_PLANE / (FAR_PLANE - NEAR_PLANE);
constexpr float DEPTH_B = -NEAR_PLANE * FAR_PLANE / (FAR_PLANE - NEAR_PLANE);
constexpr float GROUND_Y = -1.5f;

int failures = 0;

void Check(bool condition, const char* what) {
  std::printf("   %s: %s\n", condition ? "ok" : "FAIL", what);
  failures += condition ? 0 : 1;
}

struct Constants {
  float projection[4];
  UINT width;
  UINT height;
  UINT cap;
  UINT long_cap;
};

struct Scene {
  UINT width;
  UINT height;
  float tan_half_x;
  std::vector<std::vector<float>> levels;  // the depth's min pyramid, down to 1 x 1 as ssr_hiz.hpp makes it
  std::vector<std::array<float, 4>> normals;
};

// Each pixel's nearest of the ground, the wall (z 40, x -30..30, up to y 6) and a box (x 2..5, z 12..15, up to y 0.5),
// the same in screen fractions at any size.
Scene MakeScene(UINT width, UINT height) {
  Scene scene = {.width = width, .height = height, .tan_half_x = TAN_HALF_Y * static_cast<float>(width) / height};
  std::vector<float> depth(static_cast<size_t>(width) * height, 1.f);
  scene.normals.assign(depth.size(), {0.f, 0.f, 0.f, 0.f});
  for (UINT y = 0; y < height; ++y) {
    for (UINT x = 0; x < width; ++x) {
      const float dx = ((((static_cast<float>(x) + 0.5f) / width) * 2.f) - 1.f) * scene.tan_half_x;
      const float dy = (1.f - (((static_cast<float>(y) + 0.5f) / height) * 2.f)) * TAN_HALF_Y;
      float nearest = 1e30f;
      std::array<float, 4> normal = {};
      if (dy < 0.f) {
        nearest = GROUND_Y / dy;
        normal = {0.f, 1.f, 0.f, 0.f};
      }
      if (40.f < nearest && std::abs(40.f * dx) <= 30.f && 40.f * dy <= 6.f && 40.f * dy >= GROUND_Y) {
        nearest = 40.f;
        normal = {0.f, 0.f, -1.f, 0.f};
      }
      // The box: slabs along the ray (1 in z per unit of t).
      const std::array<float, 3> direction = {dx, dy, 1.f};
      const std::array<float, 3> low = {2.f, GROUND_Y, 12.f};
      const std::array<float, 3> high = {5.f, 0.5f, 15.f};
      float enter = 0.f;
      float leave = 1e30f;
      int axis = -1;
      for (int a = 0; a < 3; ++a) {
        if (direction[a] == 0.f) continue;
        const float t0 = low[a] / direction[a];
        const float t1 = high[a] / direction[a];
        const float t_near = std::min(t0, t1);
        if (t_near > enter) {
          enter = t_near;
          axis = a;
        }
        leave = std::min(leave, std::max(t0, t1));
      }
      if (axis >= 0 && enter <= leave && enter < nearest) {
        nearest = enter;
        normal = {0.f, 0.f, 0.f, 0.f};
        normal[axis] = (direction[axis] > 0.f) ? -1.f : 1.f;
      }
      if (nearest < 1e29f) {
        depth[(static_cast<size_t>(y) * width) + x] = DEPTH_A + (DEPTH_B / nearest);
        scene.normals[(static_cast<size_t>(y) * width) + x] = normal;
      }
    }
  }
  scene.levels.push_back(depth);
  for (UINT level = 1; level < static_cast<UINT>(std::bit_width(std::max(width, height))); ++level) {
    const UINT level_width = std::max(width >> level, 1u);
    const UINT level_height = std::max(height >> level, 1u);
    const UINT above_width = std::max(width >> (level - 1), 1u);
    const UINT above_height = std::max(height >> (level - 1), 1u);
    const auto& above = scene.levels.back();
    std::vector<float> next(level_width * level_height, 1.f);
    for (UINT y = 0; y < level_height; ++y) {
      for (UINT x = 0; x < level_width; ++x) {
        // As ssr_hiz_reduce: 2 x 2, and 3 at an odd size's last row or column (2160 halves to 135, then 67).
        const UINT rows = (y == level_height - 1 && (above_height & 1u) != 0) ? 3 : 2;
        const UINT columns = (x == level_width - 1 && (above_width & 1u) != 0) ? 3 : 2;
        float least = 1.f;
        for (UINT sy = 0; sy < rows; ++sy) {
          for (UINT sx = 0; sx < columns; ++sx) {
            least = std::min(least, above[(std::min((y * 2) + sy, above_height - 1) * above_width)
                                          + std::min((x * 2) + sx, above_width - 1)]);
          }
        }
        next[(y * level_width) + x] = least;
      }
    }
    scene.levels.push_back(next);
  }
  return scene;
}

// Includes relative to the file that includes them (D3D_COMPILE_STANDARD_FILE_INCLUDE takes nested ones from the first
// file's folder).
class RelativeInclude final : public ID3DInclude {
 public:
  explicit RelativeInclude(std::filesystem::path root) : root_(std::move(root)) {}

  HRESULT __stdcall Open(D3D_INCLUDE_TYPE, LPCSTR name, LPCVOID parent, LPCVOID* data, UINT* bytes) noexcept override {
    const auto folder = folders_.find(parent);
    const std::filesystem::path path = ((folder != folders_.end()) ? folder->second : root_) / name;
    std::ifstream file(path, std::ios::binary);
    if (!file) return E_FAIL;
    auto* text = new std::string(std::istreambuf_iterator<char>(file), {});
    folders_[text->data()] = path.parent_path();
    *data = text->data();
    *bytes = static_cast<UINT>(text->size());
    texts_[text->data()] = text;
    return S_OK;
  }

  HRESULT __stdcall Close(LPCVOID data) noexcept override {
    delete texts_[data];
    texts_.erase(data);
    return S_OK;
  }

 private:
  std::filesystem::path root_;
  std::map<LPCVOID, std::filesystem::path> folders_;
  std::map<LPCVOID, std::string*> texts_;
};

ComPtr<ID3D11ComputeShader> Compile(ID3D11Device* device, const std::filesystem::path& path, bool control) {
  const std::array<D3D_SHADER_MACRO, 2> macros = {{{"FFX_SSSR_CONTROL_CAP_ENDED_HITS", "1"}, {nullptr, nullptr}}};
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  std::ifstream file(path, std::ios::binary);
  const std::string source(std::istreambuf_iterator<char>(file), {});
  RelativeInclude include(path.parent_path());
  const HRESULT result = D3DCompile(source.data(), source.size(), path.filename().string().c_str(),
                                    control ? macros.data() : nullptr, &include, "main", "cs_5_0",
                                    D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, code.GetAddressOf(), errors.GetAddressOf());
  if (FAILED(result)) {
    std::printf("FAIL: compile: %s\n",
                (errors != nullptr) ? static_cast<const char*>(errors->GetBufferPointer()) : "no message");
    return nullptr;
  }
  ComPtr<ID3D11ComputeShader> shader;
  if (FAILED(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr,
                                         shader.GetAddressOf()))) {
    return nullptr;
  }
  return shader;
}

// The march over `scene`: a function (shader, cap) -> u0 per pixel. Exits the test when a resource fails.
auto MarchOver(ID3D11Device* device, ID3D11DeviceContext* context, const Scene& scene) {
  std::vector<D3D11_SUBRESOURCE_DATA> level_data(scene.levels.size());
  for (UINT index = 0; index < level_data.size(); ++index) {
    level_data[index] = {.pSysMem = scene.levels[index].data(), .SysMemPitch = std::max(scene.width >> index, 1u) * 4};
  }
  const D3D11_TEXTURE2D_DESC depth_desc = {
      .Width = scene.width, .Height = scene.height, .MipLevels = static_cast<UINT>(level_data.size()), .ArraySize = 1,
      .Format = DXGI_FORMAT_R32_FLOAT, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_IMMUTABLE,
      .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  ComPtr<ID3D11Texture2D> depth;
  ComPtr<ID3D11ShaderResourceView> depth_view;
  const D3D11_SUBRESOURCE_DATA normal_data = {.pSysMem = scene.normals.data(), .SysMemPitch = scene.width * 16};
  D3D11_TEXTURE2D_DESC normal_desc = depth_desc;
  normal_desc.MipLevels = 1;
  normal_desc.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
  ComPtr<ID3D11Texture2D> normals;
  ComPtr<ID3D11ShaderResourceView> normal_view;
  const D3D11_BUFFER_DESC out_desc = {
      .ByteWidth = scene.width * scene.height * 16, .Usage = D3D11_USAGE_DEFAULT,
      .BindFlags = D3D11_BIND_UNORDERED_ACCESS, .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED,
      .StructureByteStride = 16};
  ComPtr<ID3D11Buffer> out;
  ComPtr<ID3D11UnorderedAccessView> out_view;
  const D3D11_BUFFER_DESC staging_desc = {
      .ByteWidth = out_desc.ByteWidth, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  ComPtr<ID3D11Buffer> staging;
  const D3D11_BUFFER_DESC constants_desc = {
      .ByteWidth = sizeof(Constants), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  ComPtr<ID3D11Buffer> constants;
  if (FAILED(device->CreateTexture2D(&depth_desc, level_data.data(), depth.GetAddressOf()))
      || FAILED(device->CreateShaderResourceView(depth.Get(), nullptr, depth_view.GetAddressOf()))
      || FAILED(device->CreateTexture2D(&normal_desc, &normal_data, normals.GetAddressOf()))
      || FAILED(device->CreateShaderResourceView(normals.Get(), nullptr, normal_view.GetAddressOf()))
      || FAILED(device->CreateBuffer(&out_desc, nullptr, out.GetAddressOf()))
      || FAILED(device->CreateUnorderedAccessView(out.Get(), nullptr, out_view.GetAddressOf()))
      || FAILED(device->CreateBuffer(&staging_desc, nullptr, staging.GetAddressOf()))
      || FAILED(device->CreateBuffer(&constants_desc, nullptr, constants.GetAddressOf()))) {
    std::printf("FAIL: resources (%u x %u)\n", scene.width, scene.height);
    std::exit(1);
  }
  return [=, width = scene.width, height = scene.height, tan_half_x = scene.tan_half_x](
             ID3D11ComputeShader* shader, UINT cap) {
    const Constants values = {.projection = {tan_half_x, TAN_HALF_Y, DEPTH_A, DEPTH_B}, .width = width,
                              .height = height, .cap = cap, .long_cap = 512};
    context->UpdateSubresource(constants.Get(), 0, nullptr, &values, 0, 0);
    context->CSSetShader(shader, nullptr, 0);
    context->CSSetConstantBuffers(0, 1, constants.GetAddressOf());
    context->CSSetShaderResources(0, 1, normal_view.GetAddressOf());
    context->CSSetShaderResources(10, 1, depth_view.GetAddressOf());
    context->CSSetUnorderedAccessViews(0, 1, out_view.GetAddressOf(), nullptr);
    context->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
    context->CopyResource(staging.Get(), out.Get());
    std::vector<std::array<float, 4>> result(static_cast<size_t>(width) * height);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
      std::memcpy(result.data(), mapped.pData, result.size() * 16);
      context->Unmap(staging.Get(), 0);
    }
    return result;
  };
}

// R-088 R3: ssr_resolve.cs from `root` and from `base_root` on the same random 4K inputs, byte for byte.
void ResolveProof(ID3D11Device* device, ID3D11DeviceContext* context, const std::filesystem::path& root,
                  const std::filesystem::path& base_root) {
  std::printf("resolve (R-088 R3) vs the base tree\n");
  const auto shader = Compile(device, root / "src\\games\\twattila\\ssr_resolve.cs_5_0.hlsl", false);
  const auto base_shader = Compile(device, base_root / "src\\games\\twattila\\ssr_resolve.cs_5_0.hlsl", false);
  if (shader == nullptr || base_shader == nullptr) {
    Check(false, "the resolve compiles in both trees");
    return;
  }
  std::mt19937 random(1204);
  const auto unit = [&] { return static_cast<float>(random() >> 8) / 16777216.f; };
  // Colours: random halfs from 2^-10 to 4 (the game's light buffer format).
  const auto half = [&] { return static_cast<uint16_t>(((5u + (random() % 13u)) << 10) | (random() & 0x3FFu)); };
  std::vector<uint16_t> reflection(static_cast<size_t>(WIDTH) * HEIGHT * 4);
  std::vector<uint16_t> history(reflection.size());
  for (auto& value : reflection) value = half();
  for (auto& value : history) value = half();
  // Depth: a floor's distances (2 m at the bottom to 400 m at the top) in 13 x 11 blocks a random 0-30% apart, 1%
  // grain.
  constexpr UINT BLOCKS_X = (WIDTH / 13) + 1;
  std::vector<float> depth(static_cast<size_t>(WIDTH) * HEIGHT);
  std::vector<float> block_scale(BLOCKS_X * ((HEIGHT / 11) + 1));
  for (auto& value : block_scale) value = 1.f + (0.3f * unit());
  // Hits: 1 / 8 not drawn (y -2), 2 / 8 not traced (-1), 1 / 8 a miss (0), the rest a confidence; x the reflected
  // length, 0-0.5 (the history's point in and off the screen with the test's matrices).
  std::vector<std::array<float, 2>> hits(depth.size());
  for (UINT y = 0; y < HEIGHT; ++y) {
    for (UINT x = 0; x < WIDTH; ++x) {
      const float distance = 2.f * std::pow(200.f, 1.f - (static_cast<float>(y) / HEIGHT))
                             * block_scale[((y / 11) * BLOCKS_X) + (x / 13)] * (1.f + (0.01f * unit()));
      depth[(y * WIDTH) + x] = DEPTH_A + (DEPTH_B / distance);
      const UINT kind = random() % 8u;
      hits[(y * WIDTH) + x] = {
          0.5f * unit(), (kind == 0) ? -2.f : (kind < 3) ? -1.f : (kind == 3) ? 0.f : std::max(unit(), 1e-3f)};
    }
  }
  // camera_VS_PS: camera_position (c0) behind the screen, projection (c5) only its _m22 / _m32 (column major: c7.z /
  // w), inv_view_projection (c21) the identity. previous_camera: previous_view_projection (c9) the identity moved by a
  // hundredth of the screen.
  std::array<float, 25 * 4> camera = {};
  camera[2] = -1.f;
  camera[(7 * 4) + 2] = DEPTH_A;
  camera[(7 * 4) + 3] = DEPTH_B;
  for (int column = 0; column < 4; ++column) camera[((21 + column) * 4) + column] = 1.f;
  std::array<float, 13 * 4> previous = {};
  for (int column = 0; column < 4; ++column) previous[((9 + column) * 4) + column] = 1.f;
  previous[(9 * 4) + 3] = 0.01f;
  previous[(10 * 4) + 3] = -0.007f;

  const auto texture = [&](DXGI_FORMAT format, const void* data, UINT pitch, ComPtr<ID3D11ShaderResourceView>* view) {
    const D3D11_TEXTURE2D_DESC desc = {
        .Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1},
        .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data, .SysMemPitch = pitch};
    ComPtr<ID3D11Texture2D> created;
    return SUCCEEDED(device->CreateTexture2D(&desc, &initial, created.GetAddressOf()))
           && SUCCEEDED(device->CreateShaderResourceView(created.Get(), nullptr, view->GetAddressOf()));
  };
  const auto buffer = [&](const void* data, UINT bytes, ComPtr<ID3D11Buffer>* created) {
    const D3D11_BUFFER_DESC desc = {
        .ByteWidth = bytes, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data};
    return SUCCEEDED(device->CreateBuffer(&desc, &initial, created->ReleaseAndGetAddressOf()));
  };
  std::array<ComPtr<ID3D11ShaderResourceView>, 4> views;
  std::array<ComPtr<ID3D11Buffer>, 3> constants;
  const D3D11_TEXTURE2D_DESC result_desc = {
      .Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
      .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS};
  D3D11_TEXTURE2D_DESC staging_desc = result_desc;
  staging_desc.Usage = D3D11_USAGE_STAGING;
  staging_desc.BindFlags = 0;
  staging_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> result;
  ComPtr<ID3D11UnorderedAccessView> result_view;
  ComPtr<ID3D11Texture2D> staging;
  const D3D11_SAMPLER_DESC sampler_desc = {
      .Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
      .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .MaxLOD = D3D11_FLOAT32_MAX};
  ComPtr<ID3D11SamplerState> sampler;
  if (!texture(DXGI_FORMAT_R16G16B16A16_FLOAT, reflection.data(), WIDTH * 8, &views[0])
      || !texture(DXGI_FORMAT_R32G32_FLOAT, hits.data(), WIDTH * 8, &views[1])
      || !texture(DXGI_FORMAT_R32_FLOAT, depth.data(), WIDTH * 4, &views[2])
      || !texture(DXGI_FORMAT_R16G16B16A16_FLOAT, history.data(), WIDTH * 8, &views[3])
      || !buffer(camera.data(), sizeof(camera), &constants[0])
      || !buffer(previous.data(), sizeof(previous), &constants[1])
      || FAILED(device->CreateTexture2D(&result_desc, nullptr, result.GetAddressOf()))
      || FAILED(device->CreateUnorderedAccessView(result.Get(), nullptr, result_view.GetAddressOf()))
      || FAILED(device->CreateTexture2D(&staging_desc, nullptr, staging.GetAddressOf()))
      || FAILED(device->CreateSamplerState(&sampler_desc, sampler.GetAddressOf()))) {
    Check(false, "the resolve's resources");
    return;
  }

  struct Case {
    const char* name;
    UINT width;
    UINT height;
    float denoise;
    float reset;
  };
  std::vector<std::array<float, 4>> first;
  for (const Case& test : {Case{"4K, denoiser on", WIDTH, HEIGHT, 1.f, 0.f},
                           Case{"2563 x 1441 view, denoiser on", ODD_WIDTH, ODD_HEIGHT, 1.f, 0.f},
                           Case{"4K, denoiser on, reset", WIDTH, HEIGHT, 1.f, 1.f},
                           Case{"4K, denoiser off", WIDTH, HEIGHT, 0.f, 0.f}}) {
    const std::array<float, 12> settings = {
        static_cast<float>(test.width), static_cast<float>(test.height), 1.f / test.width, 1.f / test.height,
        test.denoise, test.reset, 0.9f, 0.f, 1.f / WIDTH, 1.f / HEIGHT, 0.f, 0.f};
    if (!buffer(settings.data(), sizeof(settings), &constants[2])) {
      Check(false, "the resolve's settings");
      return;
    }
    const auto run = [&](ID3D11ComputeShader* resolve) {
      constexpr std::array<float, 4> CLEAR = {0.123f, -4.f, 7.f, 1.f};
      context->ClearUnorderedAccessViewFloat(result_view.Get(), CLEAR.data());
      context->CSSetShader(resolve, nullptr, 0);
      const std::array<ID3D11ShaderResourceView*, 4> raw_views = {
          views[0].Get(), views[1].Get(), views[2].Get(), views[3].Get()};
      const std::array<ID3D11Buffer*, 3> raw_constants = {constants[0].Get(), constants[1].Get(), constants[2].Get()};
      context->CSSetShaderResources(0, 4, raw_views.data());
      context->CSSetConstantBuffers(0, 3, raw_constants.data());
      context->CSSetSamplers(0, 1, sampler.GetAddressOf());
      context->CSSetUnorderedAccessViews(0, 1, result_view.GetAddressOf(), nullptr);
      context->Dispatch((WIDTH + 7) / 8, (HEIGHT + 7) / 8, 1);
      context->CopyResource(staging.Get(), result.Get());
      std::vector<std::array<float, 4>> pixels(static_cast<size_t>(WIDTH) * HEIGHT);
      D3D11_MAPPED_SUBRESOURCE mapped = {};
      if (SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
        for (UINT y = 0; y < HEIGHT; ++y) {
          std::memcpy(&pixels[static_cast<size_t>(y) * WIDTH],
                      static_cast<const char*>(mapped.pData) + (static_cast<size_t>(y) * mapped.RowPitch), WIDTH * 16);
        }
        context->Unmap(staging.Get(), 0);
      }
      return pixels;
    };
    const auto today = run(shader.Get());
    const auto base = run(base_shader.Get());
    size_t apart = 0;
    size_t written = 0;
    for (size_t pixel = 0; pixel < today.size(); ++pixel) {
      apart += (std::memcmp(&today[pixel], &base[pixel], 16) != 0) ? 1 : 0;
      written += (today[pixel][1] != -4.f) ? 1 : 0;
    }
    std::printf("   %s: %zu pixels written (the view's %u), %zu apart from the base's\n", test.name, written,
                test.width * test.height, apart);
    Check(written == static_cast<size_t>(test.width) * test.height && apart == 0,
          (std::string("R3: the resolve writes the view and equals the base tree's to the bit, ") + test.name).c_str());
    // CONTROL: the history reaches pixels (the 4K denoised result apart from the reset's and the denoiser-off one's).
    if (first.empty()) {
      first = today;
    } else if (test.width == WIDTH) {
      size_t blended = 0;
      for (size_t pixel = 0; pixel < today.size(); ++pixel) {
        blended += (std::memcmp(&today[pixel], &first[pixel], 16) != 0) ? 1 : 0;
      }
      std::printf("   %s: %zu pixels apart from the first case's\n", test.name, blended);
      Check(blended > 0,
            (std::string("CONTROL: the history blended into the first case's pixels, not into ") + test.name).c_str());
    }
  }
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::printf("usage: tests.exe <repo root> [<base root>]\n");
    return 2;
  }
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &level, 1,
                               D3D11_SDK_VERSION, device.GetAddressOf(), nullptr, context.GetAddressOf()))) {
    std::printf("FAIL: no device\n");
    return 1;
  }
  const std::filesystem::path root = argv[1];
  const std::filesystem::path path = root / "test\\tw_sssr_hits\\sssr_hits.cs_5_0.hlsl";
  const auto today = Compile(device.Get(), path, false);
  const auto control = Compile(device.Get(), path, true);
  if (today == nullptr || control == nullptr) return 1;
  const std::filesystem::path base_root = (argc > 2) ? std::filesystem::path(argv[2]) : std::filesystem::path();
  ComPtr<ID3D11ComputeShader> base_today;
  if (!base_root.empty()) {
    base_today = Compile(device.Get(), base_root / "test\\tw_sssr_hits\\sssr_hits.cs_5_0.hlsl", false);
    if (base_today == nullptr) return 1;
  }

  {
    const auto run = MarchOver(device.Get(), context.Get(), MakeScene(WIDTH, HEIGHT));
    for (const UINT cap : {8u, 64u}) {
      std::printf("step cap %u\n", cap);
      const auto fixed = run(today.Get(), cap);
      const auto amd = run(control.Get(), cap);
      int traced = 0;
      int ran_out = 0;
      int ran_out_moved = 0;
      int amd_valid = 0;
      int amd_taken = 0;
      int fixed_taken = 0;
      int hits_moved = 0;
      int others_apart = 0;
      for (size_t pixel = 0; pixel < fixed.size(); ++pixel) {
        if (fixed[pixel][0] < 0.f) continue;
        ++traced;
        amd_valid += (amd[pixel][3] != 0.f) ? 1 : 0;
        if (fixed[pixel][0] != 0.f) {
          ++ran_out;
          ran_out_moved += (fixed[pixel][2] == 0.f) ? 1 : 0;
          amd_taken += (amd[pixel][1] > 0.f) ? 1 : 0;
          fixed_taken += (fixed[pixel][1] > 0.f) ? 1 : 0;
        } else {
          hits_moved += (fixed[pixel][2] == 0.f) ? 1 : 0;
          others_apart += (std::memcmp(&fixed[pixel][1], &amd[pixel][1], sizeof(float)) != 0) ? 1 : 0;
        }
      }
      std::printf(
          "   %d rays traced; %d (%.1f%%) ran out of steps (%d of them end elsewhere at 512 steps); AMD's valid_hit "
          "true for %d\n",
          traced, ran_out, 100.0 * ran_out / std::max(traced, 1), ran_out_moved, amd_valid);
      std::printf(
          "   rays that ran out of steps with confidence > 0: CONTROL (AMD's) %d (%.2f%% of the rays), today's %d\n",
          amd_taken, 100.0 * amd_taken / std::max(traced, 1), fixed_taken);
      std::printf("   the other rays: %d end elsewhere at 512 steps, %d confidences apart from the control's\n",
                  hits_moved, others_apart);
      if (base_today != nullptr) {
        const auto base = run(base_today.Get(), cap);
        size_t apart = 0;
        for (size_t pixel = 0; pixel < fixed.size(); ++pixel) {
          apart += (std::memcmp(&fixed[pixel], &base[pixel], 16) != 0) ? 1 : 0;
        }
        std::printf("   R1: %zu pixels apart from the base tree's\n", apart);
        Check(apart == 0, "R1: the march equal to the base tree's to the bit");
      }
      if (cap != 8u) continue;
      Check(traced > 10000 * AREA_OVER_BEFORE, "the ground's rays traced");
      Check(amd_valid == traced, "AMD's valid_hit true for every ray (its check is dead)");
      Check(ran_out > 100 * AREA_OVER_BEFORE, "rays that ran out of steps at cap 8");
      Check(amd_taken > 0, "CONTROL: AMD's takes some of them (must, else the scene shows nothing)");
      Check(fixed_taken == 0, "today's takes none of them");
      Check(hits_moved == 0, "a ray that found its hit ends where the 512-step march ends");
      Check(others_apart == 0, "every other ray's confidence the control's to the bit");
    }
  }
  if (!base_root.empty()) {
    // R1 at an odd size whose pyramid needs max(..., 1) (R-088 key SHOULD 1).
    const auto run = MarchOver(device.Get(), context.Get(), MakeScene(ODD_WIDTH, ODD_HEIGHT));
    for (const UINT cap : {8u, 64u}) {
      const auto fixed = run(today.Get(), cap);
      const auto base = run(base_today.Get(), cap);
      size_t apart = 0;
      for (size_t pixel = 0; pixel < fixed.size(); ++pixel) {
        apart += (std::memcmp(&fixed[pixel], &base[pixel], 16) != 0) ? 1 : 0;
      }
      std::printf("%u x %u, step cap %u: R1: %zu pixels apart from the base tree's\n", ODD_WIDTH, ODD_HEIGHT, cap,
                  apart);
      Check(apart == 0, "R1: the march equal to the base tree's to the bit (odd size, max(..., 1) reached)");
    }
    ResolveProof(device.Get(), context.Get(), root, base_root);
  }
  std::printf("%s\n", (failures == 0) ? "ALL OK" : "FAILED");
  return (failures == 0) ? 0 : 1;
}
