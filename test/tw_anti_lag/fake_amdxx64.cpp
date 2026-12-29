// A driver library with AMD's name for tests.cpp: it notes every call of AMD's header (ffx_antilag2_dx11.h) in the order they come.
#include <windows.h>
#include <d3d11.h>

#include "src/games/twattila/ffx_antilag2/ffx_antilag2_dx11.h"

#include "fake_amdxx64.h"

namespace {

FakeDriver driver;

struct Api : AMD::AntiLag2DX11::IAmdDxExtAntiLagApi {
  unsigned int references = 0;
  unsigned int AddRef() override { return ++references; }
  unsigned int Release() override {
    driver.note({'R', 0, 0});
    return --references;
  }
  HRESULT UpdateAntiLagStateDx11(AMD::AntiLag2DX11::APIData_v1* data) override {
    if (data == nullptr) {
      driver.note({'U', 0, 0});
      return driver.delay_answer;
    }
    const bool whole = data->uiSize == sizeof(*data) && data->uiVersion == 1;
    driver.note({(whole ? 'M' : '?'), data->eMode, data->maxFPS});
    return driver.mode_answer;
  }
};
Api api;

}  // namespace

extern "C" __declspec(dllexport) FakeDriver* Driver() { return &driver; }

extern "C" __declspec(dllexport) HRESULT __cdecl AmdDxExtCreate11(ID3D11Device* device, AMD::AntiLag2DX11::IAmdDxExtInterface** out) {
  const bool asked_right = device == nullptr && *reinterpret_cast<const unsigned __int64*>(out) == 0xbf380ebc5ab4d0a6;
  driver.note({(asked_right ? 'C' : '?'), 0, 0});
  *out = nullptr;
  if (driver.create_answer != S_OK) return driver.create_answer;
  api.AddRef();
  *out = &api;
  return S_OK;
}
