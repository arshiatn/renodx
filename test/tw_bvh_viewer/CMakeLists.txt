# tw_bvh_viewer.dll: NVIDIA's Real-Time BVH Viewer 1.1.0 for the helper's recorder build (viewer.cpp). VIEWER_SOURCE is the folder of
# https://github.com/NVIDIA-RTX/Real-Time-BVH-Viewer (commit d4447f7), taken as it is: nothing of it is copied or changed here.
# Its licence (NVIDIA Software License Agreement, 8.5 and 8.9): used on this PC only, the dll is never given on, no speeds published.
cmake_minimum_required(VERSION 3.16)
project(tw_bvh_viewer LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(VIEWER_SOURCE "" CACHE PATH "Real-Time-BVH-Viewer")

set(BVHVIEWER_BUILD_VK OFF CACHE BOOL "" FORCE)
add_subdirectory("${VIEWER_SOURCE}/BvhViewer" "${CMAKE_CURRENT_BINARY_DIR}/BvhViewer")
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../../external/minhook" "${CMAKE_CURRENT_BINARY_DIR}/minhook")

# Her Sampler's D3D12 half without its injection (BvhvSamplerD3D12.cpp, BvhvSampler.exe).
set(SAMPLER "${VIEWER_SOURCE}/Sampler/Source")
add_library(tw_bvh_viewer SHARED
    viewer.cpp
    "${SAMPLER}/BvhvSamplerD3D12/Dx12Hooks.cpp"
    "${SAMPLER}/BvhvSamplerD3D12/Dx12Layer.cpp"
    "${SAMPLER}/BvhvSamplerD3D12/Dx12PipelineComputeStateTracker.cpp"
    "${SAMPLER}/Common/Connection.cpp"
)
target_compile_definitions(tw_bvh_viewer PRIVATE
    WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS _SILENCE_CXX17_CODECVT_HEADER_DEPRECATION_WARNING
    BVHVIEWER_D3D12_MODULE_NAME=tw_bvh_viewer
)
target_compile_options(tw_bvh_viewer PRIVATE /Zc:preprocessor)
target_include_directories(tw_bvh_viewer PRIVATE
    "${SAMPLER}" "${SAMPLER}/Common" "${SAMPLER}/BvhvSamplerD3D12" "${VIEWER_SOURCE}/BvhViewer/Source/D3D12"
    "${BVHVIEWER_NVAPI_PATH}"
)
target_link_libraries(tw_bvh_viewer PRIVATE NvBvhViewerD3D12 minhook "${BVHVIEWER_NVAPI_LIB_PATH}")
