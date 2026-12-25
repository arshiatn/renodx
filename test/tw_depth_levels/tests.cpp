#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <span>
#include <vector>

using Microsoft::WRL::ComPtr;
static std::span<const unsigned char> __depth_levels;
static int fail_at = 0;
static int calls = 0;
// The sole retained test reference lets us check that failed construction drops
// every production reference, including those indirectly held by mip views.
static ComPtr<ID3D11Texture2D> observed_texture;
static HRESULT TestCreateTexture2D(ID3D11Device* device, const D3D11_TEXTURE2D_DESC* desc,
                                   const D3D11_SUBRESOURCE_DATA* data, ID3D11Texture2D** out) {
  if (++calls == fail_at) return E_OUTOFMEMORY;
  const auto hr = device->CreateTexture2D(desc, data, out);
  if (SUCCEEDED(hr)) observed_texture = *out;
  return hr;
}
static HRESULT TestCreateShaderResourceView(ID3D11Device* device, ID3D11Resource* resource,
                                            const D3D11_SHADER_RESOURCE_VIEW_DESC* desc,
                                            ID3D11ShaderResourceView** out) {
  if (++calls == fail_at) return E_OUTOFMEMORY;
  return device->CreateShaderResourceView(resource, desc, out);
}
static HRESULT TestCreateUnorderedAccessView(ID3D11Device* device, ID3D11Resource* resource,
                                             const D3D11_UNORDERED_ACCESS_VIEW_DESC* desc,
                                             ID3D11UnorderedAccessView** out) {
  if (++calls == fail_at) return E_OUTOFMEMORY;
  return device->CreateUnorderedAccessView(resource, desc, out);
}
#include "depth_levels_under_test.hpp"
#include "test/tw_device.hpp"
static int log_lines = 0;
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char*) { ++log_lines; }

#define CHECK(x)                                  \
  do {                                            \
    if (!(x)) {                                   \
      std::printf("FAIL %d: %s\n", __LINE__, #x); \
      std::exit(1);                               \
    }                                             \
  } while (false)
namespace levels = twattila::depth_levels;

// Every level's texels (the depth's bits, its texel's place).
static std::vector<std::vector<std::array<UINT, 2>>> ReadLevels(ID3D11Device* device, ID3D11DeviceContext* context) {
  ID3D11Texture2D* const texture = levels::internal::runtime.objects.texture.Get();
  D3D11_TEXTURE2D_DESC desc;
  texture->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  CHECK(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &staging)));
  context->CopyResource(staging.Get(), texture);
  std::vector<std::vector<std::array<UINT, 2>>> read(desc.MipLevels);
  for (UINT level = 0; level < desc.MipLevels; ++level) {
    const UINT width = std::max(1u, desc.Width >> level);
    const UINT height = std::max(1u, desc.Height >> level);
    read[level].resize(size_t{width} * height);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    CHECK(SUCCEEDED(context->Map(staging.Get(), level, D3D11_MAP_READ, 0, &mapped)));
    for (UINT y = 0; y < height; ++y) {
      std::memcpy(&read[level][size_t{y} * width], static_cast<const char*>(mapped.pData) + size_t{y} * mapped.RowPitch, size_t{width} * 8);
    }
    context->Unmap(staging.Get(), level);
  }
  return read;
}

// A view of 530 x 274 in a depth of 1024 x 512 (DLSS below 100 %), told by the caller's share or by SetUsedSize: every texel of a level that
// holds a pixel of the view is the whole depth's build's, the last, partly covered one of a row or column too; nothing past the view's last
// block of 32 pixels is written (but a group of 8 x 8's other texels). Written before its data, 12-25 (OLD50 S1, OLD52 S2).
static void ViewPart(ID3D11Device* device, ID3D11DeviceContext* context) {
  constexpr UINT WIDTH = 1024, HEIGHT = 512, VIEW_WIDTH = 530, VIEW_HEIGHT = 274;
  constexpr UINT POISON = 0xDEADBEEFu;
  std::vector<float> pixels(size_t{WIDTH} * HEIGHT);
  for (size_t index = 0; index < pixels.size(); ++index) pixels[index] = static_cast<float>((index * 7919) % 65521) / 65521.f;
  const D3D11_TEXTURE2D_DESC desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32_FLOAT, .SampleDesc = {.Count = 1},
                                     .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA data = {.pSysMem = pixels.data(), .SysMemPitch = WIDTH * sizeof(float)};
  ComPtr<ID3D11Texture2D> depth;
  ComPtr<ID3D11ShaderResourceView> view;
  CHECK(SUCCEEDED(device->CreateTexture2D(&desc, &data, &depth)));
  CHECK(SUCCEEDED(device->CreateShaderResourceView(depth.Get(), nullptr, &view)));
  levels::internal::runtime.objects = {};
  CHECK(levels::Build(context, view.Get()));
  const auto whole = ReadLevels(device, context);
  CHECK(whole.size() == levels::internal::LEVELS);
  for (const bool told : {false, true}) {
    for (const ComPtr<ID3D11UnorderedAccessView>& level : levels::internal::runtime.objects.level_writes) {
      constexpr std::array<UINT, 4> VALUES = {POISON, POISON, POISON, POISON};
      context->ClearUnorderedAccessViewUint(level.Get(), VALUES.data());
    }
    levels::SetUsedSize(told ? std::array<UINT, 2>{VIEW_WIDTH, VIEW_HEIGHT} : std::array<UINT, 2>{});
    CHECK(levels::Build(context, view.Get(), told ? std::array<float, 2>{1.f, 1.f} : std::array<float, 2>{float(VIEW_WIDTH) / WIDTH, float(VIEW_HEIGHT) / HEIGHT}));
    const auto built = ReadLevels(device, context);
    size_t other = 0, past = 0, inside = 0, outside = 0;
    for (UINT level = 0; level < levels::internal::LEVELS; ++level) {
      const UINT texel = 2u << level;
      const UINT width = WIDTH / texel;
      const auto written = [&](UINT view_size) { return ((view_size + 31) / 32 * 32 / texel + 7) / 8 * 8; };
      for (size_t index = 0; index < built[level].size(); ++index) {
        const auto x = static_cast<UINT>(index % width);
        const auto y = static_cast<UINT>(index / width);
        if (x * texel < VIEW_WIDTH && y * texel < VIEW_HEIGHT) {
          ++inside;
          other += built[level][index] != whole[level][index];
        } else if (x >= written(VIEW_WIDTH) || y >= written(VIEW_HEIGHT)) {
          ++outside;
          past += built[level][index][0] != POISON;
        }
      }
    }
    std::printf("the view's part, %s: %zu of %zu texels with a pixel of it differ from the whole build's, %zu of %zu past it written (0, 0)\n",
                told ? "SetUsedSize" : "the caller's share", other, inside, past, outside);
    CHECK(other == 0 && past == 0 && inside > 40000 && outside > 40000);
  }
  levels::SetUsedSize({0, 0});
}

int main(int argc, char** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);  // a crash keeps every line printed before it (R-670)
  CHECK(argc == 2 || argc == 3);
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  CHECK(SUCCEEDED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0,
                                    D3D11_SDK_VERSION, &device, nullptr, &context)));
  ComPtr<ID3DBlob> shader, errors;
  const std::wstring shader_path(argv[1], argv[1] + std::strlen(argv[1]));
  CHECK(SUCCEEDED(D3DCompileFromFile(shader_path.c_str(), nullptr, nullptr, "main", "cs_5_0", 0, 0, &shader, &errors)));
  __depth_levels = {static_cast<const unsigned char*>(shader->GetBufferPointer()), shader->GetBufferSize()};
  std::array<float, 64 * 64> pixels;
  pixels.fill(0.5f);
  D3D11_TEXTURE2D_DESC desc = {.Width = 64, .Height = 64, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32_FLOAT, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA data = {.pSysMem = pixels.data(), .SysMemPitch = 64 * sizeof(float)};
  ComPtr<ID3D11Texture2D> depth;
  ComPtr<ID3D11ShaderResourceView> depth_view;
  CHECK(SUCCEEDED(device->CreateTexture2D(&desc, &data, &depth)));
  CHECK(SUCCEEDED(device->CreateShaderResourceView(depth.Get(), nullptr, &depth_view)));
  auto& objects = levels::internal::runtime.objects;
  if (argc == 3) {  // a planted fault: this row alone
    ViewPart(device.Get(), context.Get());
    return 0;
  }
  for (int step = 1; step <= 12; ++step) {
    objects = {};
    observed_texture.Reset();
    calls = 0;
    fail_at = step;
    CHECK(!levels::Build(context.Get(), depth_view.Get()));
    CHECK(calls == step);
    CHECK(objects.depth_width == 0 && objects.depth_height == 0);
    CHECK(!objects.texture && !objects.view);
    for (UINT i = 0; i < levels::internal::LEVELS; ++i) {
      CHECK(!objects.level_views[i] && !objects.level_writes[i]);
    }
    if (observed_texture) {
      observed_texture->AddRef();
      CHECK(observed_texture->Release() == 1);
    }
    fail_at = 0;
    CHECK(!levels::Build(context.Get(), depth_view.Get()));
    CHECK(calls == step);  // cooldown did not attempt any allocation
    objects.retry_after = std::chrono::steady_clock::now() - std::chrono::seconds(1);
    calls = 0;
    auto result = levels::Build(context.Get(), depth_view.Get());
    CHECK(result && calls == 12 && objects.depth_width == 64 && objects.depth_height == 64);
    for (UINT i = 0; i < levels::internal::LEVELS; ++i) {
      CHECK(objects.level_views[i] && objects.level_writes[i]);
    }
    CHECK(levels::Build(context.Get(), depth_view.Get()).Get() == result.Get());
    CHECK(calls == 12);  // complete same-size cache reused
    D3D11_TEXTURE2D_DESC staging_desc;
    objects.texture->GetDesc(&staging_desc);
    staging_desc.Usage = D3D11_USAGE_STAGING;
    staging_desc.BindFlags = 0;
    staging_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> staging;
    CHECK(SUCCEEDED(device->CreateTexture2D(&staging_desc, nullptr, &staging)));
    context->CopyResource(staging.Get(), objects.texture.Get());
    for (UINT i = 0; i < levels::internal::LEVELS; ++i) {
      D3D11_MAPPED_SUBRESOURCE mapped = {};
      CHECK(SUCCEEDED(context->Map(staging.Get(), i, D3D11_MAP_READ, 0, &mapped)));
      CHECK(*static_cast<const UINT*>(mapped.pData) == 0x3f000000u);
      context->Unmap(staging.Get(), i);
    }
    std::printf("PASS allocation step %d: rollback, cooldown, same-size recovery, five mip readbacks\n", step);
  }
  // A failed resize must discard the previous cache and recover at the new size.
  desc.Width = 128;
  depth_view.Reset();
  depth.Reset();
  CHECK(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &depth)));
  CHECK(SUCCEEDED(device->CreateShaderResourceView(depth.Get(), nullptr, &depth_view)));
  calls = 0;
  fail_at = 12;
  CHECK(!levels::Build(context.Get(), depth_view.Get()));
  CHECK(!objects.view && !objects.texture && objects.depth_width == 0);
  for (UINT i = 0; i < levels::internal::LEVELS; ++i) CHECK(!objects.level_views[i] && !objects.level_writes[i]);
  // A failure that lasts is tried again each second and logged once; the next streak is logged again.
  const int logged = log_lines;
  for (int attempt = 0; attempt < 3; ++attempt) {
    objects.retry_after = {};
    calls = 0;
    fail_at = 1;
    CHECK(!levels::Build(context.Get(), depth_view.Get()) && calls == 1);
  }
  CHECK(log_lines == logged);
  objects.retry_after = {};
  fail_at = 0;
  CHECK(levels::Build(context.Get(), depth_view.Get()) && objects.depth_width == 128);
  desc.Width = 256;
  depth_view.Reset();
  depth.Reset();
  CHECK(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &depth)));
  CHECK(SUCCEEDED(device->CreateShaderResourceView(depth.Get(), nullptr, &depth_view)));
  calls = 0;
  fail_at = 1;
  CHECK(!levels::Build(context.Get(), depth_view.Get()) && log_lines == logged + 1);
  fail_at = 0;
  ViewPart(device.Get(), context.Get());
  context->ClearState();
  context->Flush();
  objects = {};
  std::puts("PASS resize recovery, one log line a failure streak");
}
