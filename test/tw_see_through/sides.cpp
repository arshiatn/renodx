/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Which side of a triangle the card's rasterizer (D3D11) and its rays (DXR) both show (src/games/twattila/drawn_side.hpp): 4,096 triangles in all
// directions, each a second time with its corners the other way round, as Attila's grass holds its own. NVIDIA room: none; asked is only which of a
// triangle's two copies is drawn. Six cameras (a left-handed world, a right-handed one, one turned upside down; the depth near to far and reversed),
// 300 to 3,000 m from the world's origin, times the rasterizer's six states: every triangle that the rasterizer draws is met by the camera's ray to
// its middle, every one that it leaves out is not; of a pair one alone unless both sides are drawn.
// sides.exe <folder of dxcompiler.dll> <repository> [--planted <mirror | front | cull>]: the rule is given a camera without its mirror, the other
// FrontCounterClockwise, the other cull mode. Exit 1: a bar failed.
#include <d3d11.h>
#include <d3dcompiler.h>

#include <cstring>
#include <random>
#include <string_view>

#include "../tw_ray_scene.hpp"
#include "src/games/twattila/drawn_side.hpp"

using gpu::ComPtr;
using namespace tw_ray_scene;
using twattila::drawn_side::Side;

namespace {

constexpr uint32_t PAIRS = 4096;
constexpr uint32_t TRIANGLES = PAIRS * 2;
constexpr UINT PICTURE = 2048;
using Matrix = std::array<double, 16>;  // four rows, a position is a column

constexpr const char* DRAWN = R"(
cbuffer Camera : register(b0) { row_major float4x4 view_projection; float3 eye; }
StructuredBuffer<float3> corners : register(t0);
RWByteAddressBuffer drawn : register(u1);
float4 place(uint vertex : SV_VertexID) : SV_Position { return mul(view_projection, float4(corners[vertex] - eye, 1.f)); }
void mark(float4 at : SV_Position, uint triangle_number : SV_PrimitiveID) { drawn.Store(triangle_number * 4u, 1u); }
)";

Matrix Product(const Matrix& a, const Matrix& b) {
  Matrix product = {};
  for (size_t row = 0; row < 4; ++row) {
    for (size_t column = 0; column < 4; ++column) {
      for (size_t step = 0; step < 4; ++step) product[(row * 4) + column] += a[(row * 4) + step] * b[(step * 4) + column];
    }
  }
  return product;
}

Matrix Inverse(const Matrix& matrix) {
  std::array<std::array<double, 8>, 4> rows = {};
  for (size_t row = 0; row < 4; ++row) {
    for (size_t column = 0; column < 4; ++column) rows[row][column] = matrix[(row * 4) + column];
    rows[row][4 + row] = 1.;
  }
  for (size_t column = 0; column < 4; ++column) {
    size_t pivot = column;
    for (size_t row = column; row < 4; ++row) pivot = (std::abs(rows[row][column]) > std::abs(rows[pivot][column])) ? row : pivot;
    std::swap(rows[pivot], rows[column]);
    const double scale = rows[column][column];
    for (double& element : rows[column]) element /= scale;
    for (size_t row = 0; row < 4; ++row) {
      if (row == column) continue;
      const double share = rows[row][column];
      for (size_t element = 0; element < 8; ++element) rows[row][element] -= share * rows[column][element];
    }
  }
  Matrix inverse;
  for (size_t element = 0; element < 16; ++element) inverse[element] = rows[element / 4][4 + (element % 4)];
  return inverse;
}

void Need(HRESULT result, const char* what) {
  if (FAILED(result)) gpu::Fail(what);
}

}  // namespace

int main(int argc, char** arguments) {
  if (argc < 3) gpu::Fail("sides.exe <folder of dxcompiler.dll> <repository> [--planted <fault>]");
  const std::string_view planted = argc > 4 ? arguments[4] : "";
  gpu::Device rays(arguments[1]);
  auto pass = rays.Compile(std::string(arguments[2]) + "\\test\\tw_see_through\\sides.hlsl", "main", {});

  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  constexpr D3D_FEATURE_LEVEL LEVEL = D3D_FEATURE_LEVEL_11_1;
  Need(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, &LEVEL, 1, D3D11_SDK_VERSION, &device, nullptr, &context), "D3D11 device");
  const auto compile = [](const char* entry, const char* target) {
    ComPtr<ID3DBlob> code;
    ComPtr<ID3DBlob> errors;
    if (FAILED(D3DCompile(DRAWN, std::strlen(DRAWN), nullptr, nullptr, nullptr, entry, target, 0, 0, &code, &errors))) gpu::Fail(errors ? static_cast<const char*>(errors->GetBufferPointer()) : entry);
    return code;
  };
  const auto vertex_code = compile("place", "vs_5_0");
  const auto pixel_code = compile("mark", "ps_5_0");
  ComPtr<ID3D11VertexShader> vertex_shader;
  ComPtr<ID3D11PixelShader> pixel_shader;
  Need(device->CreateVertexShader(vertex_code->GetBufferPointer(), vertex_code->GetBufferSize(), nullptr, &vertex_shader), "vertex shader");
  Need(device->CreatePixelShader(pixel_code->GetBufferPointer(), pixel_code->GetBufferSize(), nullptr, &pixel_shader), "pixel shader");

  std::mt19937 random(31);
  std::uniform_real_distribution<float> unit(-1.f, 1.f);
  int failed = 0;
  uint32_t judged = 0;
  for (uint32_t camera = 0; camera < 6; ++camera) {
    const double reach = 300. + (camera * 540.);
    const Vector eye = {static_cast<float>(reach), 40.f, static_cast<float>(-reach)};
    // Along the world's -x and +z, a little down; `sideways` mirrors the picture in a right-handed world.
    const Vector ahead = Sized({-1.f, -.2f, .8f}, 1.f);
    const bool right_handed = (camera % 3) == 1;
    Vector sideways = Sized(Cross({0.f, (camera % 3) == 2 ? -1.f : 1.f, 0.f}, ahead), 1.f);
    const Vector up = Cross(ahead, sideways);
    if (right_handed) sideways = {-sideways[0], -sideways[1], -sideways[2]};
    const Matrix view = {sideways[0], sideways[1], sideways[2], 0., up[0], up[1], up[2], 0., ahead[0], ahead[1], ahead[2], 0., 0., 0., 0., 1.};  // from the eye
    constexpr double NEAR_PLANE = .5;
    constexpr double FAR_PLANE = 5000.;
    const bool reversed = camera >= 3;
    const double at_near = reversed ? 1. : 0.;
    const double slope = reversed ? NEAR_PLANE / (NEAR_PLANE - FAR_PLANE) : FAR_PLANE / (FAR_PLANE - NEAR_PLANE);
    const Matrix projection = {1.2, 0., .001, 0., 0., 1.2, -.0007, 0., 0., 0., slope, (at_near - slope) * NEAR_PLANE, 0., 0., 1., 0.};  // with a jitter
    const Matrix view_projection = Product(projection, view);
    const Matrix from_eye = {1., 0., 0., -eye[0], 0., 1., 0., -eye[1], 0., 0., 1., -eye[2], 0., 0., 0., 1.};
    // As rt_core.hpp keeps it: the depth from the far plane.
    Matrix clip_rows = Product(view_projection, from_eye);
    for (size_t column = 0; column < 4; ++column) clip_rows[8 + column] -= clip_rows[12 + column];
    const Matrix inverse = Inverse(clip_rows);
    std::array<float, 16> clip_to_world;
    for (size_t element = 0; element < 16; ++element) clip_to_world[element] = static_cast<float>(inverse[element]);
    if (planted == "mirror") {
      const Matrix unmirrored = Inverse(Product(projection, {1., 0., 0., 0., 0., 1., 0., 0., 0., 0., 1., 0., 0., 0., 0., 1.}));
      for (size_t element = 0; element < 16; ++element) clip_to_world[element] = static_cast<float>(unmirrored[element]);
    }

    std::vector<Triangle> triangles(TRIANGLES);
    std::vector<Vector> middles(TRIANGLES);
    for (uint32_t pair = 0; pair < PAIRS; ++pair) {
      const float depth = 15.f + (10.f * unit(random));
      const Vector middle = {eye[0] + (depth * (ahead[0] + (.6f * unit(random) * sideways[0]) + (.6f * unit(random) * up[0]))),
                             eye[1] + (depth * (ahead[1] + (.6f * unit(random) * sideways[1]) + (.6f * unit(random) * up[1]))),
                             eye[2] + (depth * (ahead[2] + (.6f * unit(random) * sideways[2]) + (.6f * unit(random) * up[2])))};
      Triangle triangle;
      Vector to_eye = Sized(Minus(eye, middle), 1.f);
      do {
        for (Vector& corner : triangle) corner = {middle[0] + (.3f * unit(random)), middle[1] + (.3f * unit(random)), middle[2] + (.3f * unit(random))};
      } while (Area(triangle) < .02 || std::abs(Dot(Sized(Cross(Minus(triangle[1], triangle[0]), Minus(triangle[2], triangle[0])), 1.f), to_eye)) < .2f);  // not edge-on: a pixel's middle is in it
      triangles[pair * 2] = triangle;
      triangles[(pair * 2) + 1] = {triangle[0], triangle[2], triangle[1]};
      middles[pair * 2] = middles[(pair * 2) + 1] = Middle(triangle);
    }

    struct Constants {
      std::array<float, 16> view_projection;
      std::array<float, 4> eye;
    } constants = {.eye = {eye[0], eye[1], eye[2], 0.f}};
    for (size_t element = 0; element < 16; ++element) constants.view_projection[element] = static_cast<float>(view_projection[element]);
    const auto buffer = [&](const void* data, UINT bytes, UINT stride, UINT bind, UINT flags, D3D11_USAGE usage = D3D11_USAGE_DEFAULT, UINT cpu = 0) {
      const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = usage, .BindFlags = bind, .CPUAccessFlags = cpu, .MiscFlags = flags, .StructureByteStride = stride};
      const D3D11_SUBRESOURCE_DATA start = {.pSysMem = data};
      ComPtr<ID3D11Buffer> made;
      Need(device->CreateBuffer(&desc, data != nullptr ? &start : nullptr, &made), "D3D11 buffer");
      return made;
    };
    const auto constant_buffer = buffer(&constants, sizeof(constants), 0, D3D11_BIND_CONSTANT_BUFFER, 0);
    const auto corner_buffer = buffer(triangles.data(), TRIANGLES * sizeof(Triangle), sizeof(Vector), D3D11_BIND_SHADER_RESOURCE, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED);
    const auto drawn_buffer = buffer(nullptr, TRIANGLES * 4, 0, D3D11_BIND_UNORDERED_ACCESS, D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS);
    const auto read_buffer = buffer(nullptr, TRIANGLES * 4, 0, 0, 0, D3D11_USAGE_STAGING, D3D11_CPU_ACCESS_READ);
    ComPtr<ID3D11ShaderResourceView> corner_view;
    ComPtr<ID3D11UnorderedAccessView> drawn_view;
    Need(device->CreateShaderResourceView(corner_buffer.Get(), nullptr, &corner_view), "corners");
    const D3D11_UNORDERED_ACCESS_VIEW_DESC raw = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER, .Buffer = {.NumElements = TRIANGLES, .Flags = D3D11_BUFFER_UAV_FLAG_RAW}};
    Need(device->CreateUnorderedAccessView(drawn_buffer.Get(), &raw, &drawn_view), "drawn");

    std::array<Scene, 3> scenes;
    for (const Side side : {Side::CLOCKWISE, Side::COUNTER_CLOCKWISE, Side::BOTH}) {
      const UINT flags = side == Side::BOTH ? D3D12_RAYTRACING_INSTANCE_FLAG_TRIANGLE_CULL_DISABLE
                                            : (side == Side::COUNTER_CLOCKWISE ? D3D12_RAYTRACING_INSTANCE_FLAG_TRIANGLE_FRONT_COUNTERCLOCKWISE : D3D12_RAYTRACING_INSTANCE_FLAG_NONE);
      // Beside the camera, as the layers' own scene stands (rt_d3d12.hpp smoke_tlas_).
      scenes[static_cast<size_t>(side)] = BuildScene(&rays, triangles, 0, 0, {{.Transform = {{1.f, 0.f, 0.f, -eye[0]}, {0.f, 1.f, 0.f, -eye[1]}, {0.f, 0.f, 1.f, -eye[2]}}, .InstanceMask = 1, .Flags = flags}});
    }
    std::vector<Vector> from_camera(TRIANGLES);
    std::ranges::transform(middles, from_camera.begin(), [&eye](const Vector& middle) { return Minus(middle, eye); });
    const auto middle_buffer = rays.Upload(from_camera.data(), from_camera.size() * sizeof(Vector));
    const auto met_buffer = rays.Buffer(TRIANGLES * 4);

    for (const D3D11_CULL_MODE cull : {D3D11_CULL_NONE, D3D11_CULL_FRONT, D3D11_CULL_BACK}) {
      for (const BOOL counter_clockwise : {FALSE, TRUE}) {
        const D3D11_RASTERIZER_DESC desc = {.FillMode = D3D11_FILL_SOLID, .CullMode = cull, .FrontCounterClockwise = counter_clockwise, .DepthClipEnable = TRUE};
        ComPtr<ID3D11RasterizerState> state;
        Need(device->CreateRasterizerState(&desc, &state), "rasterizer state");
        constexpr std::array<UINT, 4> NONE = {};
        context->ClearUnorderedAccessViewUint(drawn_view.Get(), NONE.data());
        context->OMSetRenderTargetsAndUnorderedAccessViews(0, nullptr, nullptr, 1, 1, drawn_view.GetAddressOf(), nullptr);
        const D3D11_VIEWPORT viewport = {.Width = PICTURE, .Height = PICTURE, .MaxDepth = 1.f};
        context->RSSetViewports(1, &viewport);
        context->RSSetState(state.Get());
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context->VSSetShader(vertex_shader.Get(), nullptr, 0);
        context->VSSetConstantBuffers(0, 1, constant_buffer.GetAddressOf());
        context->VSSetShaderResources(0, 1, corner_view.GetAddressOf());
        context->PSSetShader(pixel_shader.Get(), nullptr, 0);
        context->Draw(TRIANGLES * 3, 0);
        context->CopyResource(read_buffer.Get(), drawn_buffer.Get());
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        Need(context->Map(read_buffer.Get(), 0, D3D11_MAP_READ, 0, &mapped), "read");
        std::vector<uint32_t> drawn(TRIANGLES);
        std::memcpy(drawn.data(), mapped.pData, TRIANGLES * 4);
        context->Unmap(read_buffer.Get(), 0);

        D3D11_RASTERIZER_DESC told = desc;
        if (planted == "front") told.FrontCounterClockwise = !told.FrontCounterClockwise;
        if (planted == "cull" && cull != D3D11_CULL_NONE) told.CullMode = (cull == D3D11_CULL_FRONT ? D3D11_CULL_BACK : D3D11_CULL_FRONT);
        const Side side = twattila::drawn_side::Of(told, clip_to_world);
        const Scene& scene = scenes[static_cast<size_t>(side)];
        rays.Bind(&pass, {{"middles", {.resource = middle_buffer.Get(), .elements = TRIANGLES, .stride = sizeof(Vector)}}, {"met", {.resource = met_buffer.Get(), .elements = TRIANGLES, .stride = 4}}}, scene.tlas->GetGPUVirtualAddress());
        gpu::Device::Set(&pass, "Eye", "eye", Vector{});
        gpu::Device::Set(&pass, "Eye", "count", TRIANGLES);
        rays.Dispatch(&pass, (TRIANGLES + 63) / 64, 1, 1);
        rays.Finish();
        const std::vector<uint32_t> met = rays.Read<uint32_t>(met_buffer.Get(), TRIANGLES);

        uint32_t other = 0;
        uint32_t pairs = 0;
        uint32_t shown = 0;
        for (uint32_t pair = 0; pair < PAIRS; ++pair) {
          const bool first = drawn[pair * 2] != 0;
          const bool second = drawn[(pair * 2) + 1] != 0;
          if (!first && !second) continue;  // out of the picture
          ++shown;
          other += (first != (met[pair * 2] == 1)) + (second != (met[(pair * 2) + 1] == 1));
          pairs += (first && second) != (cull == D3D11_CULL_NONE) ? 1 : 0;
        }
        judged += shown;
        const bool good = other == 0 && pairs == 0 && shown > PAIRS / 2;
        failed += good ? 0 : 1;
        std::printf("%s camera %u (%s-handed%s, depth %s) cull %d front %s: %u pairs in the picture, %u triangles drawn and not met or the other way round, %u pairs not one of two\n",
                    good ? "ok  " : "FAIL", camera, right_handed ? "right" : "left", (camera % 3) == 2 ? ", upside down" : "", reversed ? "reversed" : "near to far", static_cast<int>(cull),
                    counter_clockwise ? "counter-clockwise" : "clockwise", shown, other, pairs);
      }
    }
  }
  std::printf("%s: %u pairs judged, %d of 36 states failed\n", failed == 0 ? "PASS" : "FAILED", judged, failed);
  return failed == 0 ? 0 : 1;
}
