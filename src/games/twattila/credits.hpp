/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <format>
#include <string>
#include <utility>

// About's lines for third-party work shared by several add-ons (their own lines stay in each add-on), and the red line
// every HDR add-on shows when it runs alone (no renodx-tw-dlaa64.exe next to it).
namespace twattila::credits {

// What a game ships of the methods several add-ons share (Methods' line names only those).
struct Shipped {
  bool psycho_v30 = true;       // PsychoV30 (else the line names PsychoV31 and PsychoV35 alone)
  bool psycho_v31 = true;       // PsychoV31 (else Musa's custom PsychoV30 and PsychoV35: both Divinity games)
  bool gtvbao = false;          // Visibility Bitmask ambient occlusion
  bool gtvbgi = false;          // Visibility Bitmask Light Bounce
  bool auto_thickness = false;  // their Auto Thickness rows
  bool ue_extended = false;     // UE Filmic Extended
  bool bend = false;            // Bend screen-space shadows
  bool smaa = false;
  bool cmaa2 = false;
  bool sssr = false;       // the reflections' FidelityFX SSSR ray march
  bool dnsr = false;       // the whole of it with its denoiser (Attila 64's Reflection Method)
  bool detours = false;    // hooks through Microsoft Detours
  bool core_math = false;  // the 64-bit Attila plugin's atan2 rational (CORE-MATH)
  bool donut = false;      // Modded Auto Exposure's metering (scene_exposure.hpp)
  bool loader_sort = false;      // the plugin's list sort (list_sort.hpp)
  bool nis = false;              // DLSS Sharpness (NVIDIA Image Scaling's NVSharpen)
  bool joint_bilateral = false;  // the screen-space shadows' upsample (svgf/joint_bilateral.hlsli)
  bool minhook = false;          // hooks through MinHook (utils/gpu_fence.hpp)
};

// About's line of those methods, with their authors and licences (Attila's texts; a game's own lines follow it).
inline std::string Methods(const Shipped& shipped) {
  std::string text = std::format("RenoDX, {}{}PsychoV35 and Hue Clip Emulation by ShortFuse. This mod uses Musa's custom "
                                 "{} and PsychoV35.",
                                 (shipped.psycho_v30 ? "PsychoV30, " : ""), (shipped.psycho_v31 ? "PsychoV31, " : ""),
                                 (shipped.psycho_v31 ? "PsychoV31" : "PsychoV30"));
  if (shipped.gtvbao || shipped.gtvbgi) {
    const bool both = shipped.gtvbao && shipped.gtvbgi;
    text += std::format(" Visibility Bitmask {}: the method of Therrien, Levesque and Gilet (2023) on GTAO (Jimenez et al. 2016), as "
                        "{} by Mirko Salm (2024){}.",
                        (both ? "ambient occlusion and Light Bounce" : (shipped.gtvbao ? "ambient occlusion" : "Light Bounce")),
                        (both ? "GT-VBAO and GT-VBGI" : (shipped.gtvbao ? "GT-VBAO" : "GT-VBGI")),
                        (shipped.auto_thickness ? "; auto thickness after Bjorn Ottosson" : ""));
  }
  if (shipped.ue_extended) text += " UE Filmic Extended by Marat (marat569), from RenoDX's UE Extended add-on, MIT License.";
  if (shipped.bend) text += "\nScreen-space shadows: Bend Studio, Copyright 2023 Sony Interactive Entertainment, Apache License 2.0.";
  if (shipped.joint_bilateral) text += " Their upsampling: Toru, Copyright (c) 2025 Carlos Lopez Jr., MIT License.";
  std::string libraries;
  for (const auto& [on, line] : {
           std::pair{shipped.gtvbgi, "Light Bounce noise: after XeGTAO, Copyright (C) 2016-2021 Intel Corporation, MIT License."},
           std::pair{shipped.smaa, "SMAA: Jimenez, Echevarria, Masia, Navarro and Gutierrez (2013), MIT License."},
           std::pair{shipped.cmaa2, "CMAA2: Filip Strugar, Copyright (c) 2018 Intel Corporation, Apache License 2.0."},
           std::pair{shipped.nis, "DLSS Sharpness: NVIDIA Image Scaling, Copyright (c) 2022-2023 NVIDIA CORPORATION & AFFILIATES, MIT License."},
           std::pair{shipped.sssr, "Reflections' ray march: AMD FidelityFX SSSR, Copyright (c) 2021 Advanced Micro Devices, MIT License."},
           std::pair{shipped.dnsr, "AMD FidelityFX reflections: AMD FidelityFX SSSR and its denoiser, Copyright (c) 2024 Advanced Micro Devices, MIT License; "
                                   "part of the denoiser after Temporal Reprojection Anti-Aliasing, Copyright (c) 2015 Playdead, MIT License."},
           std::pair{shipped.detours, "Hooks: Microsoft Detours, Copyright (c) Microsoft Corporation, MIT License."},
           std::pair{shipped.minhook, "MinHook, Copyright (C) 2009-2017 Tsuda Kageyu, BSD 2-Clause License."},
           std::pair{shipped.core_math, "Game-code atan2: CORE-MATH, Copyright (c) 2022-2026 Alexei Sibidanov and Paul Zimmermann, MIT License."},
           std::pair{shipped.donut, "Modded Auto Exposure: NVIDIA Donut, Copyright (c) 2014-2021 NVIDIA CORPORATION, MIT License."},
           std::pair{shipped.loader_sort, "Scenery list sort: after the 64-bit Attila loader 1.3.28, Copyright (c) 2026 Sol Invictus, MIT License."},
       }) {
    if (on) libraries += (libraries.empty() ? "" : " ") + std::string(line);
  }
  if (!libraries.empty()) text += "\n" + libraries;
  return text;
}

constexpr const char* FULL_DOWNLOAD_NOTE = "DLSS, FSR, XeSS, Frame Generation and ray tracing need the full download from GitHub: github.com/arshiatn/renodx/releases";

// What ships with the Total War helper (renodx-tw-dlaa64.exe; Shogun 2's, Ryse's and Expeditions: Rome's ray tracing too).
constexpr const char* HELPER =
    "NVIDIA DLSS (Super Resolution, Ray Reconstruction and Frame Generation), NVIDIA Reflex, Streamline, "
    "NVAPI, the Opacity Micro-Map SDK, SHaRC, RTXDI, RTXPT and NRD: NVIDIA Corporation, under NVIDIA's licenses (this "
    "software contains source code provided by NVIDIA Corporation). NRD's sampling sequence: NVIDIA MathLib, Copyright (c) 2021 "
    "NVIDIA CORPORATION, MIT License. The reflections' bent normal: NVIDIA RTX Remix, Copyright (c) 2023-2024 NVIDIA "
    "CORPORATION, MIT License. The Nsight Graphics SDK: NVIDIA Corporation (Apache "
    "License 2.0). NVIDIA, GeForce "
    "RTX, NVIDIA RTX, DLSS and Reflex are trademarks and/or registered trademarks of NVIDIA Corporation. DirectX "
    "Agility SDK: Microsoft. Ray tracing: ideas from Embark Studios' kajiya (MIT) and Bustanity's "
    "Phantom FX (MIT). Paired-neighbour reuse patterns and the blue-noise masks of the sun shadows and Ray-Traced AO: NVIDIA Falcor, Copyright "
    "(c) 2020 NVIDIA Corporation, BSD 3-Clause License (its text: FALCOR_PAIRING_LICENSE.md). AMD FSR with Ray Regeneration: Advanced Micro Devices, Inc. (MIT License). "
    "XeSS: Intel Corporation (Intel Simplified Software License). NRD's shader packing: NVIDIA ShaderMake, Copyright (c) 2014-2023 "
    "NVIDIA CORPORATION, MIT License. Surface directions from the depth buffer: NVIDIA's vk_animated_clusters sample, Copyright (c) "
    "2018-2026 NVIDIA CORPORATION, Apache License 2.0. Every license ships with the mod.";

// The main published methods behind Attila's lighting; docs/licenses/CREDITS.txt (it ships with the mod) names them all.
constexpr const char* PAPERS =
    "Path tracing and light reuse: ReSTIR GI (Ouyang et al. 2021), Generalized Resampled Importance Sampling (Lin et al. "
    "2022) and NVIDIA's RTXPT sample. Everyone whose work this mod uses is named in CREDITS.txt, in the licenses folder.";

// The add-ons compiling the NGX SDK's header for DLSS's presets (Ryse's; Shogun 2's, which hooks the game's own DLSS
// with it). DLSS itself, Streamline and frame generation run in the helper (HELPER).
constexpr const char* NGX_HEADER =
    "NVIDIA DLSS's presets: the NGX SDK's header (NVIDIA RTX SDKs license); NVIDIA and DLSS are trademarks and/or "
    "registered trademarks of NVIDIA Corporation. Every license ships with the mod.";

// The ACES reference rendering transform (Tales of Arise's and Expeditions: Rome's UE Extended).
constexpr const char* ACES =
    "ACES: Copyright (C) 2015 Academy of Motion Picture Arts and Sciences (A.M.P.A.S.). Portions contributed by others "
    "as indicated. All rights reserved. License and disclaimer: ACES_LICENSE.md.";

}  // namespace twattila::credits
