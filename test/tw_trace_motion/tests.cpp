// aa_dlaa_prepare's motion (src/games/twattila) on the GPU: R-875 (gbf_ F5) and R-872 (critic X24).
// A 64 x 48 render, the bridge's motion target as in game (R16G16_FLOAT), the depth an R32_FLOAT texture, the cameras in
// the game's registers (rows on column vectors). Expected motion on the CPU (double). Bars set before any data:
// 1. F5: frame N's first trace request reads frame N's motion. NEW ORDER (WriteTraceMotion: the motion target alone
//    bound, before the request) within max(0.02 px, 1e-3 x |expected|) on every pixel, and bit-equal to the AA pass's
//    full binding on the same inputs. OLD ORDER (the target as frame N-1's AA pass left it) must miss that bar on at
//    least 90 % of the pixels (else the case does not discriminate: FAIL).
// 2. X24 at infinity: an infinite far plane, every pixel at depth 1 (inverse w exactly 0), the camera turned 1 degree:
//    the rotation's motion within the same bar, all finite; census "at infinity" = every pixel.
// 3. X24 behind: every point 1 unit behind last frame's camera: motion exactly 0 on every pixel (both components' bits
//    0; R-1969 12-17: NVIDIA's form, DLSS SR guide 310.6.0 3.6.1.1 `if (PrevClipPos.w > 0)`, in place of R-872's "off
//    the screen"); census "behind" = every pixel.
// 4. FP16 saturation, not a control: every point 1e-5 in front of last frame's camera plane (every expected motion past
//    65504): every stored value finite, each component past 65504 stored as +-65504 with its sign, for both shaders.
//    D3D11.3 functional spec 3.2.2: a conversion to a lower range float rounds to zero, a value past its range gives
//    the largest finite one, not infinity (typed stores and f32tof16 alike; w1_gq item 18 measured it on the GPU and
//    WARP). Motion past FP16 is never a non-finite cause; census "beyond FP16" (new) = every pixel, an information count.
// 5. The view depth's change (aa_dlaa_prepare_depth, RT_SCENE_MOTION_DEPTH, R-2381) [NV: NRD README.md:442 "viewZprev = viewZ +
//    mv.z", a view depth here being clip w]: the camera moved 0.7 on along the view and turned 3 degrees, into R16G16B16A16_FLOAT
//    and R32G32B32A32_FLOAT: x and y bit-equal to the plain shader's in two channels of the same width, z within 1e-3 of last
//    frame's w less this one's in double (1e-3 x its size more in 16 bits), w 0. A still camera: z exactly 0. A reset: all 0.
//    CONTROL: the plain shader into four channels (its z is a copy of x or y) must miss z's bar on 90 % of the pixels.
// Case 2 again untraced (g_taa_census 0; R-2322c N7, 12-19): the census at u3 stays 0, the motion bit-equal.
// Every case: census "non-finite at the guard" 0. The CONTROL is judged on the motion alone (the base has no census).
// tests.exe <shader folder> new|base|dry: new = this tree's shader (every bar); base = the base's (the CONTROL: cases 2
// and 3 must FAIL, else they do not discriminate; case 4 must pass); dry = compile and reflect only (no device).
#include <windows.h>
#include <d3d11.h>
#include <d3d11shader.h>
#include <d3dcompiler.h>
#include <DirectXPackedVector.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <format>
#include <string>
#include <vector>

#include "../tw_device.hpp"

using Microsoft::WRL::ComPtr;
using Matrix = std::array<double, 16>;  // rows on column vectors

constexpr UINT W = 64, H = 48;
constexpr double NEAR_Z = 0.5, FAR_Z = 1000.0, SX = 1.2, SY = 1.6, FP16_LARGEST = 65504.0;
static ComPtr<ID3D11Device> device;
static ComPtr<ID3D11DeviceContext> context;

static Matrix Multiply(const Matrix& a, const Matrix& b) {
  Matrix result = {};
  for (int row = 0; row < 4; ++row) {
    for (int column = 0; column < 4; ++column) {
      for (int k = 0; k < 4; ++k) result[row * 4 + column] += a[row * 4 + k] * b[k * 4 + column];
    }
  }
  return result;
}

// Gauss-Jordan with partial pivots.
static Matrix Inverse(Matrix m) {
  Matrix inverse = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  for (int column = 0; column < 4; ++column) {
    int pivot = column;
    for (int row = column + 1; row < 4; ++row) {
      if (std::fabs(m[row * 4 + column]) > std::fabs(m[pivot * 4 + column])) pivot = row;
    }
    for (int k = 0; k < 4; ++k) {
      std::swap(m[column * 4 + k], m[pivot * 4 + k]);
      std::swap(inverse[column * 4 + k], inverse[pivot * 4 + k]);
    }
    const double scale = 1.0 / m[column * 4 + column];
    for (int k = 0; k < 4; ++k) {
      m[column * 4 + k] *= scale;
      inverse[column * 4 + k] *= scale;
    }
    for (int row = 0; row < 4; ++row) {
      if (row == column) continue;
      const double factor = m[row * 4 + column];
      for (int k = 0; k < 4; ++k) {
        m[row * 4 + k] -= factor * m[column * 4 + k];
        inverse[row * 4 + k] -= factor * inverse[column * 4 + k];
      }
    }
  }
  return inverse;
}

static std::array<double, 4> Apply(const Matrix& m, const std::array<double, 4>& v) {
  std::array<double, 4> result = {};
  for (int row = 0; row < 4; ++row) {
    for (int k = 0; k < 4; ++k) result[row] += m[row * 4 + k] * v[k];
  }
  return result;
}

static Matrix Translation(double x, double y, double z) { return {1, 0, 0, x, 0, 1, 0, y, 0, 0, 1, z, 0, 0, 0, 1}; }

static Matrix Yaw(double degrees) {
  const double c = std::cos(degrees * 3.14159265358979323846 / 180.0), s = std::sin(degrees * 3.14159265358979323846 / 180.0);
  return {c, 0, s, 0, 0, 1, 0, 0, -s, 0, c, 0, 0, 0, 0, 1};
}

// D3D's perspective (depth 0 near, 1 far); an infinite far plane: depth 1 - near / z.
static Matrix Perspective(bool infinite) {
  const double a = infinite ? 1.0 : FAR_Z / (FAR_Z - NEAR_Z);
  const double b = infinite ? -NEAR_Z : -NEAR_Z * FAR_Z / (FAR_Z - NEAR_Z);
  return {SX, 0, 0, 0, 0, SY, 0, 0, 0, 0, a, b, 0, 0, 1, 0};
}

// One frame's cameras (this frame's view-projection as drawn, its inverse, last frame's) and depth.
struct Frame {
  Matrix now;
  Matrix inverse;
  Matrix before;
  std::vector<float> depth;
  bool reset = false;
};

// The expected motion (pixels, x right, y down) of `frame` at each pixel: aa_dlaa_prepare's formula in double, a point
// at infinity as a direction.
static std::vector<std::array<double, 2>> Expected(const Frame& frame) {
  std::vector<std::array<double, 2>> motion(size_t{W} * H);
  for (UINT y = 0; y < H; ++y) {
    for (UINT x = 0; x < W; ++x) {
      const double ndc_x = (x + 0.5) / W * 2.0 - 1.0, ndc_y = 1.0 - (y + 0.5) / H * 2.0;
      auto world = Apply(frame.inverse, {ndc_x, ndc_y, frame.depth[size_t{y} * W + x], 1.0});
      if (world[3] != 0.0) {
        for (double& value : world) value /= world[3];
      }
      const auto now = Apply(frame.now, world);
      const auto before = Apply(frame.before, world);
      motion[size_t{y} * W + x] = {(before[0] / before[3] - now[0] / now[3]) * 0.5 * W, (before[1] / before[3] - now[1] / now[3]) * -0.5 * H};
    }
  }
  return motion;
}

struct Shader {
  ComPtr<ID3DBlob> code;
  ComPtr<ID3D11ComputeShader> shader;
  // b0 / b1 sizes and the variables' offsets.
  UINT settings_size = 0, taa_size = 0;
  UINT metrics = UINT_MAX, debug = UINT_MAX, view_projection = UINT_MAX, inverse = UINT_MAX, previous = UINT_MAX, reset = UINT_MAX;
  UINT census = UINT_MAX;  // the base's shader has none
};

static bool Compile(const std::filesystem::path& folder, Shader* shader, const wchar_t* name = L"aa_dlaa_prepare.cs_5_0.hlsl") {
  ComPtr<ID3DBlob> errors;
  if (FAILED(D3DCompileFromFile((folder / name).c_str(), nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE, "main",
                                "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &shader->code, &errors))) {
    std::printf("%ls not compiled: %s\n", name, errors ? static_cast<const char*>(errors->GetBufferPointer()) : "");
    return false;
  }
  ComPtr<ID3D11ShaderReflection> reflection;
  if (FAILED(D3DReflect(shader->code->GetBufferPointer(), shader->code->GetBufferSize(), IID_PPV_ARGS(&reflection)))) return false;
  for (const char* name : {"aa_settings", "aa_taa"}) {
    auto* buffer = reflection->GetConstantBufferByName(name);
    D3D11_SHADER_BUFFER_DESC desc = {};
    if (FAILED(buffer->GetDesc(&desc))) return false;
    if (std::string(name) == "aa_settings") {
      shader->settings_size = desc.Size;
    } else {
      shader->taa_size = desc.Size;
    }
    for (UINT index = 0; index < desc.Variables; ++index) {
      D3D11_SHADER_VARIABLE_DESC variable = {};
      buffer->GetVariableByIndex(index)->GetDesc(&variable);
      const std::string variable_name = variable.Name;
      if (variable_name == "g_aa_metrics") shader->metrics = variable.StartOffset;
      if (variable_name == "g_dlaa_debug") shader->debug = variable.StartOffset;
      if (variable_name == "g_taa_view_projection") shader->view_projection = variable.StartOffset;
      if (variable_name == "g_taa_inverse_view_projection") shader->inverse = variable.StartOffset;
      if (variable_name == "g_taa_previous_view_projection") shader->previous = variable.StartOffset;
      if (variable_name == "g_taa_reset") shader->reset = variable.StartOffset;
      if (variable_name == "g_taa_census") shader->census = variable.StartOffset;
    }
  }
  return shader->metrics != UINT_MAX && shader->debug != UINT_MAX && shader->view_projection != UINT_MAX && shader->inverse != UINT_MAX
         && shader->previous != UINT_MAX && shader->reset != UINT_MAX;
}

static ComPtr<ID3D11Buffer> Constants(const std::vector<uint8_t>& bytes) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>((bytes.size() + 15) / 16 * 16), .Usage = D3D11_USAGE_DEFAULT,
                                  .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  std::vector<uint8_t> padded(desc.ByteWidth, 0);
  std::memcpy(padded.data(), bytes.data(), bytes.size());
  const D3D11_SUBRESOURCE_DATA init = {.pSysMem = padded.data()};
  ComPtr<ID3D11Buffer> buffer;
  device->CreateBuffer(&desc, &init, &buffer);
  return buffer;
}

struct Targets {
  ComPtr<ID3D11Texture2D> colour, depth, motion;
  ComPtr<ID3D11UnorderedAccessView> colour_uav, depth_uav, motion_uav;
};

static Targets MakeTargets(DXGI_FORMAT motion_format = DXGI_FORMAT_R16G16_FLOAT) {
  Targets targets;
  const auto make = [](DXGI_FORMAT format, ComPtr<ID3D11Texture2D>* texture, ComPtr<ID3D11UnorderedAccessView>* uav) {
    const D3D11_TEXTURE2D_DESC desc = {.Width = W, .Height = H, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {1, 0},
                                       .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS};
    device->CreateTexture2D(&desc, nullptr, texture->GetAddressOf());
    device->CreateUnorderedAccessView(texture->Get(), nullptr, uav->GetAddressOf());
  };
  make(DXGI_FORMAT_R16G16B16A16_FLOAT, &targets.colour, &targets.colour_uav);
  make(DXGI_FORMAT_R32_FLOAT, &targets.depth, &targets.depth_uav);
  make(motion_format, &targets.motion, &targets.motion_uav);
  return targets;
}

// One dispatch of `frame` into `targets` (`motion_alone`: WriteTraceMotion's binding, the colour and depth targets
// unbound), the census (five counts; `traced`: its flag) into `census`.
static void Dispatch(const Shader& shader, const Frame& frame, const Targets& targets, bool motion_alone, std::array<uint32_t, 5>* census,
                     bool traced = true) {
  std::vector<uint8_t> settings(shader.settings_size, 0), taa(shader.taa_size, 0);
  const std::array<float, 4> metrics = {1.f / W, 1.f / H, static_cast<float>(W), static_cast<float>(H)};
  std::memcpy(settings.data() + shader.metrics, metrics.data(), 16);
  for (const auto& [offset, matrix] : {std::pair{shader.view_projection, &frame.now}, std::pair{shader.inverse, &frame.inverse},
                                       std::pair{shader.previous, &frame.before}}) {
    std::array<float, 16> values = {};
    std::ranges::transform(*matrix, values.begin(), [](double value) { return static_cast<float>(value); });
    std::memcpy(taa.data() + offset, values.data(), 64);
  }
  const float reset = frame.reset ? 1.f : 0.f;
  std::memcpy(taa.data() + shader.reset, &reset, 4);
  if (shader.census != UINT_MAX) {
    const float flag = traced ? 1.f : 0.f;
    std::memcpy(taa.data() + shader.census, &flag, 4);
  }
  const std::array<ComPtr<ID3D11Buffer>, 2> constants = {Constants(settings), Constants(taa)};
  const D3D11_TEXTURE2D_DESC depth_desc = {.Width = W, .Height = H, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32_FLOAT,
                                           .SampleDesc = {1, 0}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA depth_data = {.pSysMem = frame.depth.data(), .SysMemPitch = W * 4};
  ComPtr<ID3D11Texture2D> depth;
  ComPtr<ID3D11ShaderResourceView> depth_view;
  device->CreateTexture2D(&depth_desc, &depth_data, &depth);
  device->CreateShaderResourceView(depth.Get(), nullptr, &depth_view);
  const D3D11_BUFFER_DESC census_desc = {.ByteWidth = 32, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS,
                                         .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS};
  const D3D11_UNORDERED_ACCESS_VIEW_DESC census_view_desc = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER,
                                                             .Buffer = {.FirstElement = 0, .NumElements = 8, .Flags = D3D11_BUFFER_UAV_FLAG_RAW}};
  const std::array<uint32_t, 8> zeros = {};
  const D3D11_SUBRESOURCE_DATA zero_data = {.pSysMem = zeros.data()};
  ComPtr<ID3D11Buffer> census_buffer;
  ComPtr<ID3D11UnorderedAccessView> census_view;
  device->CreateBuffer(&census_desc, &zero_data, &census_buffer);
  device->CreateUnorderedAccessView(census_buffer.Get(), &census_view_desc, &census_view);
  // t0 (the frame's colour) unbound: reads 0. t2-t4 (object motion) unbound: none.
  ID3D11ShaderResourceView* views[2] = {nullptr, depth_view.Get()};
  ID3D11UnorderedAccessView* uavs[4] = {(motion_alone ? nullptr : targets.colour_uav.Get()), (motion_alone ? nullptr : targets.depth_uav.Get()),
                                        targets.motion_uav.Get(), census_view.Get()};
  ID3D11Buffer* buffers[2] = {constants[0].Get(), constants[1].Get()};
  context->CSSetShader(shader.shader.Get(), nullptr, 0);
  context->CSSetShaderResources(0, 2, views);
  context->CSSetUnorderedAccessViews(0, 4, uavs, nullptr);
  context->CSSetConstantBuffers(0, 2, buffers);
  context->Dispatch((W + 7) / 8, (H + 7) / 8, 1);
  context->ClearState();
  const D3D11_BUFFER_DESC staging_desc = {.ByteWidth = 32, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  ComPtr<ID3D11Buffer> staging;
  device->CreateBuffer(&staging_desc, nullptr, &staging);
  context->CopyResource(staging.Get(), census_buffer.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped);
  std::memcpy(census->data(), mapped.pData, 20);
  context->Unmap(staging.Get(), 0);
}

// The motion target's texels as floats, 16 or 32 bits, two or four channels (those it has not: 0).
static std::vector<std::array<float, 4>> ReadChannels(const Targets& targets) {
  D3D11_TEXTURE2D_DESC desc = {};
  targets.motion->GetDesc(&desc);
  const bool half = desc.Format == DXGI_FORMAT_R16G16_FLOAT || desc.Format == DXGI_FORMAT_R16G16B16A16_FLOAT;
  const size_t channels = (desc.Format == DXGI_FORMAT_R16G16_FLOAT || desc.Format == DXGI_FORMAT_R32G32_FLOAT ? 2 : 4);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  device->CreateTexture2D(&desc, nullptr, &staging);
  context->CopyResource(staging.Get(), targets.motion.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped);
  std::vector<std::array<float, 4>> texels(size_t{W} * H);
  for (size_t index = 0; index < texels.size(); ++index) {
    const auto* row = static_cast<const uint8_t*>(mapped.pData) + ((index / W) * mapped.RowPitch);
    for (size_t channel = 0; channel < channels; ++channel) {
      const size_t at = ((index % W) * channels) + channel;
      texels[index][channel] = (half ? DirectX::PackedVector::XMConvertHalfToFloat(reinterpret_cast<const DirectX::PackedVector::HALF*>(row)[at])
                                     : reinterpret_cast<const float*>(row)[at]);
    }
  }
  context->Unmap(staging.Get(), 0);
  return texels;
}

// The motion target's values (FP16 read back as float).
static std::vector<std::array<float, 2>> ReadMotion(const Targets& targets) {
  D3D11_TEXTURE2D_DESC desc = {};
  targets.motion->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  device->CreateTexture2D(&desc, nullptr, &staging);
  context->CopyResource(staging.Get(), targets.motion.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped);
  std::vector<std::array<float, 2>> motion(size_t{W} * H);
  for (UINT y = 0; y < H; ++y) {
    const auto* row = reinterpret_cast<const uint16_t*>(static_cast<const uint8_t*>(mapped.pData) + size_t{y} * mapped.RowPitch);
    for (UINT x = 0; x < W; ++x) {
      for (UINT channel = 0; channel < 2; ++channel) {
        const uint16_t half = row[x * 2 + channel];
        const uint32_t sign = (half >> 15) & 1u, exponent = (half >> 10) & 0x1Fu, fraction = half & 0x3FFu;
        float value = 0.f;
        if (exponent == 31) {
          value = (fraction != 0) ? NAN : INFINITY;
        } else if (exponent == 0) {
          value = std::ldexp(static_cast<float>(fraction), -24);
        } else {
          value = std::ldexp(static_cast<float>(fraction | 0x400u), static_cast<int>(exponent) - 25);
        }
        motion[size_t{y} * W + x][channel] = sign ? -value : value;
      }
    }
  }
  context->Unmap(staging.Get(), 0);
  return motion;
}

// Pixels within max(0.02 px, 1e-3 x |expected|) of the expected motion (finite).
static size_t Within(const std::vector<std::array<float, 2>>& motion, const std::vector<std::array<double, 2>>& expected) {
  size_t within = 0;
  for (size_t index = 0; index < motion.size(); ++index) {
    bool ok = true;
    for (int channel = 0; channel < 2; ++channel) {
      const double error = std::fabs(static_cast<double>(motion[index][channel]) - expected[index][channel]);
      ok = ok && std::isfinite(motion[index][channel]) && error <= std::max(0.02, 1e-3 * std::fabs(expected[index][channel]));
    }
    within += ok ? 1 : 0;
  }
  return within;
}

static std::vector<float> Depth(double view_z, bool infinite) {
  const Matrix projection = Perspective(infinite);
  const auto clip = Apply(projection, {0.0, 0.0, view_z, 1.0});
  return std::vector<float>(size_t{W} * H, static_cast<float>(clip[2] / clip[3]));
}

int main(int argc, char** argv) {
  if (argc < 3) return 2;
  const std::filesystem::path folder = argv[1];
  const std::string mode = argv[2];
  Shader shader;
  if (!Compile(folder, &shader)) {
    std::printf("TRACE MOTION: the shader not compiled or reflected: FAIL\n");
    return 1;
  }
  // The base has none.
  Shader depth_shader;
  if ((mode == "new" || std::filesystem::exists(folder / L"aa_dlaa_prepare_depth.cs_5_0.hlsl")) && !Compile(folder, &depth_shader, L"aa_dlaa_prepare_depth.cs_5_0.hlsl")) {
    std::printf("TRACE MOTION: the shader with the view depth's change not compiled or reflected: FAIL\n");
    return 1;
  }
  if (mode == "dry") {
    std::printf("dry run: aa_dlaa_prepare compiled and reflected (%s); rows: 1 F5 order, 2 X24 at infinity, 3 X24 behind, 4 FP16 "
                "saturation (not a control); %u x %u, 4 dispatches + 1 control, < 0.1 GPU min, < 0.01 GB\n",
                folder.string().c_str(), W, H);
    return 0;
  }
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr,
                               &context))) {
    std::printf("TRACE MOTION: no device: FAIL\n");
    return 1;
  }
  device->CreateComputeShader(shader.code->GetBufferPointer(), shader.code->GetBufferSize(), nullptr, &shader.shader);
  const bool control = mode == "base";
  int failures = 0;
  const size_t pixels = size_t{W} * H;
  const auto line = [&](const char* row, bool passed, const std::string& numbers) {
    std::printf("%s: %s: %s\n", row, numbers.c_str(), passed ? "ok" : "FAIL");
    failures += passed ? 0 : 1;
  };

  // 1. F5: frame N-1 (camera moved 0.2 right), then frame N (0.5 right, 0.1 up).
  if (!control) {
    const Matrix projection = Perspective(false);
    std::vector<float> depth(pixels);
    for (UINT y = 0; y < H; ++y) {
      for (UINT x = 0; x < W; ++x) depth[size_t{y} * W + x] = Depth(3.0 + 0.05 * x + 0.03 * y, false)[0];
    }
    const Matrix view_n2 = Translation(0.2, 0.0, 0.0), view_n1 = Translation(0.0, 0.0, 0.0), view_n = Translation(-0.5, -0.1, 0.0);
    const Frame last = {.now = Multiply(projection, view_n1), .inverse = Inverse(Multiply(projection, view_n1)),
                        .before = Multiply(projection, view_n2), .depth = depth};
    const Frame frame = {.now = Multiply(projection, view_n), .inverse = Inverse(Multiply(projection, view_n)),
                         .before = Multiply(projection, view_n1), .depth = depth};
    const auto expected = Expected(frame);
    const Targets targets = MakeTargets();
    std::array<uint32_t, 5> census = {};
    Dispatch(shader, last, targets, false, &census);  // frame N-1's AA pass
    const size_t old_within = Within(ReadMotion(targets), expected);
    Dispatch(shader, frame, targets, true, &census);  // frame N's first trace request (WriteTraceMotion)
    const auto early = ReadMotion(targets);
    const size_t new_within = Within(early, expected);
    const Targets full_targets = MakeTargets();
    std::array<uint32_t, 5> full_census = {};
    Dispatch(shader, frame, full_targets, false, &full_census);  // frame N's AA pass
    const bool same = std::memcmp(early.data(), ReadMotion(full_targets).data(), pixels * 8) == 0;
    line("1 F5 NEW ORDER", new_within == pixels && same && census == std::array<uint32_t, 5>{},
         std::format("{} of {} pixels within the bar, bit-equal to the AA pass's binding: {}, census {} {} {} {} {}", new_within, pixels,
                     same ? "yes" : "no", census[0], census[1], census[2], census[3], census[4]));
    line("1 F5 OLD ORDER (must miss)", old_within * 10 <= pixels,
         std::format("{} of {} pixels within the bar (frame N-1's motion read at frame N's request)", old_within, pixels));
  }

  // 2. X24 at infinity: the sky of an infinite far plane, the camera turned 1 degree.
  {
    const Matrix projection = Perspective(true);
    // Its inverse exactly (w = (z - depth) / near: 0 at depth 1 in float too).
    const Matrix inverse = {1.0 / SX, 0, 0, 0, 0, 1.0 / SY, 0, 0, 0, 0, 0, 1, 0, 0, -1.0 / NEAR_Z, 1.0 / NEAR_Z};
    const Frame frame = {.now = projection, .inverse = inverse, .before = Multiply(projection, Yaw(1.0)),
                         .depth = std::vector<float>(pixels, 1.f)};
    const Targets targets = MakeTargets();
    std::array<uint32_t, 5> census = {};
    Dispatch(shader, frame, targets, false, &census);
    const auto motion = ReadMotion(targets);
    const size_t within = Within(motion, Expected(frame));
    const bool motion_ok = within == pixels;
    const bool passed = control ? !motion_ok : (motion_ok && census[0] == pixels && census[4] == 0);
    line(control ? "2 X24 at infinity (CONTROL: must fail)" : "2 X24 at infinity", passed,
         std::format("{} of {} pixels within the bar, census at infinity {}, non-finite at the guard {}", within, pixels, census[0], census[4]));
    if (!control) {
      const Targets untraced_targets = MakeTargets();
      std::array<uint32_t, 5> untraced = {};
      Dispatch(shader, frame, untraced_targets, false, &untraced, false);
      const bool same = std::memcmp(motion.data(), ReadMotion(untraced_targets).data(), pixels * 8) == 0;
      line("2 X24 at infinity, untraced", same && untraced == std::array<uint32_t, 5>{} && shader.census != UINT_MAX,
           std::format("motion bit-equal: {}, census at infinity {}", same ? "yes" : "no", untraced[0]));
    }
  }

  // 3. and 4.: points 2 units in front of the camera; last frame's camera 3 units forward (1 behind it), or 2 - 1e-5.
  for (const double forward : {3.0, 2.0 - 1e-5}) {
    const bool behind = forward > 2.0;
    const Matrix projection = Perspective(false);
    const Frame frame = {.now = projection, .inverse = Inverse(projection), .before = Multiply(projection, Translation(0.0, 0.0, -forward)),
                         .depth = Depth(2.0, false)};
    const auto expected = Expected(frame);
    const Targets targets = MakeTargets();
    std::array<uint32_t, 5> census = {};
    Dispatch(shader, frame, targets, false, &census);
    const auto motion = ReadMotion(targets);
    size_t finite = 0, zero = 0, off_screen = 0, beyond = 0, saturated = 0;
    for (size_t index = 0; index < pixels; ++index) {
      const bool all_finite = std::isfinite(motion[index][0]) && std::isfinite(motion[index][1]);
      finite += all_finite ? 1 : 0;
      zero += (motion[index][0] == 0.f && !std::signbit(motion[index][0]) && motion[index][1] == 0.f && !std::signbit(motion[index][1])) ? 1 : 0;
      off_screen += (all_finite && (std::fabs(motion[index][0]) >= W || std::fabs(motion[index][1]) >= H)) ? 1 : 0;
      beyond += (std::fabs(expected[index][0]) > FP16_LARGEST || std::fabs(expected[index][1]) > FP16_LARGEST) ? 1 : 0;
      bool held = all_finite;
      for (int channel = 0; channel < 2; ++channel) {
        if (std::fabs(expected[index][channel]) > FP16_LARGEST) {
          held = held && motion[index][channel] == std::copysign(FP16_LARGEST, expected[index][channel]);
        }
      }
      saturated += held ? 1 : 0;
    }
    const bool motion_ok = behind ? (zero == pixels) : (finite == pixels && beyond == pixels && saturated == pixels);
    const bool census_ok = (behind ? census[1] == pixels : (census[2] == pixels && census[1] == 0)) && census[4] == 0;
    // 4: the same bar for both shaders (the base has no census).
    const bool passed = behind ? (control ? !motion_ok : (motion_ok && census_ok)) : (motion_ok && (control || census_ok));
    const std::string row = behind ? (control ? "3 X24 behind (CONTROL: must fail)" : "3 X24 behind") : "4 FP16 saturation (not a control)";
    line(row.c_str(), passed,
         std::format("finite {} of {}, exactly 0 {}, off the screen {}, expected beyond FP16 {}, stored +-65504 {}, census behind {} "
                     "beyond FP16 {} non-finite at the guard {}",
                     finite, pixels, zero, off_screen, beyond, saturated, census[1], census[2], census[4]));
  }
  // 5. The view depth's change.
  if (!control) {
    device->CreateComputeShader(depth_shader.code->GetBufferPointer(), depth_shader.code->GetBufferSize(), nullptr, &depth_shader.shader);
    const Matrix projection = Perspective(false);
    std::vector<float> depth(pixels);
    for (UINT y = 0; y < H; ++y) {
      for (UINT x = 0; x < W; ++x) depth[size_t{y} * W + x] = Depth(3.0 + 0.05 * x + 0.03 * y, false)[0];
    }
    const Frame moving = {.now = projection, .inverse = Inverse(projection), .before = Multiply(projection, Multiply(Yaw(3.0), Translation(0.0, 0.0, 0.7))), .depth = depth};
    Frame still = moving;
    still.before = still.now;
    Frame reset = moving;
    reset.reset = true;
    // The pixels whose z is over its bar away from last frame's w less this one's.
    const auto z_misses = [&](const std::vector<std::array<float, 4>>& texels, double share) {
      size_t misses = 0;
      for (size_t index = 0; index < pixels; ++index) {
        auto world = Apply(moving.inverse, {((static_cast<double>(index % W) + 0.5) / W * 2.0) - 1.0, 1.0 - ((static_cast<double>(index / W) + 0.5) / H * 2.0), depth[index], 1.0});
        for (double& value : world) value /= world[3];
        const double further = Apply(moving.before, world)[3] - Apply(moving.now, world)[3];
        misses += (std::fabs(double{texels[index][2]} - further) <= 1e-3 + (share * std::fabs(further)) ? 0 : 1);
      }
      return misses;
    };
    struct Width {
      const char* name;
      DXGI_FORMAT two;
      DXGI_FORMAT four;
      double share;
    };
    for (const Width& width : {Width{"16 bits", DXGI_FORMAT_R16G16_FLOAT, DXGI_FORMAT_R16G16B16A16_FLOAT, 1e-3},
                               Width{"32 bits", DXGI_FORMAT_R32G32_FLOAT, DXGI_FORMAT_R32G32B32A32_FLOAT, 0.0}}) {
      std::array<uint32_t, 5> census = {};
      const auto made = [&](const Shader& by, const Frame& frame, DXGI_FORMAT format) {
        const Targets targets = MakeTargets(format);
        Dispatch(by, frame, targets, true, &census);
        return ReadChannels(targets);
      };
      const auto plain = made(shader, moving, width.two);
      const auto deep = made(depth_shader, moving, width.four);
      const auto stood = made(depth_shader, still, width.four);
      const auto started = made(depth_shader, reset, width.four);
      size_t same = 0;
      size_t zero_w = 0;
      size_t zero_still = 0;
      size_t zero_reset = 0;
      for (size_t index = 0; index < pixels; ++index) {
        same += (std::memcmp(plain[index].data(), deep[index].data(), 2 * sizeof(float)) == 0 ? 1 : 0);
        zero_w += (deep[index][3] == 0.f ? 1 : 0);
        zero_still += (stood[index][2] == 0.f ? 1 : 0);
        zero_reset += (started[index] == std::array<float, 4>{} ? 1 : 0);
      }
      const size_t misses = z_misses(deep, width.share);
      const size_t control_misses = z_misses(made(shader, moving, width.four), width.share);
      line(std::format("5 the view depth's change, {}", width.name).c_str(),
           same == pixels && misses == 0 && zero_w == pixels && zero_still == pixels && zero_reset == pixels && census == std::array<uint32_t, 5>{},
           std::format("x and y the plain shader's {} of {}, z over its bar {}, w 0 {}, a still camera's z 0 {}, a reset all 0 {}, census {} {} {} {} {}", same, pixels, misses, zero_w,
                       zero_still, zero_reset, census[0], census[1], census[2], census[3], census[4]));
      line(std::format("5 CONTROL the plain shader into four channels, {} (must miss)", width.name).c_str(), control_misses * 10 >= pixels * 9,
           std::format("z over its bar {} of {}", control_misses, pixels));
    }
  }
  std::printf(failures == 0 ? "TRACE MOTION (%s) ALL PASSED\n" : "TRACE MOTION (%s): %d FAILED\n", mode.c_str(), failures);
  return failures == 0 ? 0 : 1;
}
