// An add-on built before the view filter (tests.cpp's old-module parts): attached to the view map (resource::shared's
// module record) without a token in the filter block, and writing clone_enabled without setting the view's bit.
#include "src/utils/resource.hpp"
#include "test/no_dialogs.hpp"

namespace resource = renodx::utils::resource;

extern "C" __declspec(dllexport) void OldAttach() {
  resource::shared.RegisterModule();
}

extern "C" __declspec(dllexport) void OldDetach() {
  resource::shared.UnregisterModule();
}

extern "C" __declspec(dllexport) void OldEnable(uint64_t handle) {
  resource::shared.data->resource_view_infos.modify_if(handle, [](std::pair<const uint64_t, resource::ResourceViewInfo>& pair) {
    pair.second.clone_enabled = true;
  });
}

// Today's installed add-ons (the erase parts, E4b / E11): built with the view filter but before the erase protocol: the
// filter's token and the view map's record, no erase token, and never asking for erase.
extern "C" __declspec(dllexport) void TodayAttach() {
  resource::view_filter.RegisterModule();
  [[maybe_unused]] const bool added = renodx::utils::cross_addon::internal::AddProtocolToken(resource::view_filter.data);
  resource::shared.RegisterModule();
}

extern "C" __declspec(dllexport) void TodayDetach() {
  resource::shared.UnregisterModule();
  renodx::utils::cross_addon::internal::RemoveProtocolToken(resource::view_filter.data);
  resource::view_filter.UnregisterModule();
}
