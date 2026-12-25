#pragma once

// The part of HLSL that rt_sway, rt_skies and rt_own_skies are written in, as C++: shaders.py turns their own text into functions over it, so the
// tests run the shipped lines without a card. A group's threads are real threads where the shader has a barrier.
#include <algorithm>
#include <array>
#include <atomic>
#include <barrier>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <thread>
#include <vector>

namespace hlsl {

using uint = uint32_t;

template <typename T, int N>
struct Parts;
template <typename T>
struct Parts<T, 2> { T x = {}, y = {}; };
template <typename T>
struct Parts<T, 3> { T x = {}, y = {}, z = {}; };
template <typename T>
struct Parts<T, 4> { T x = {}, y = {}, z = {}, w = {}; };

template <typename T, int N>
struct Vec : Parts<T, N> {
  Vec() = default;
  Vec(T all) {
    for (int part = 0; part < N; ++part) (*this)[part] = all;
  }
  template <typename... Rest>
    requires(sizeof...(Rest) == N - 2)
  Vec(T first, T second, Rest... rest) {
    const std::array<T, N> given = {first, second, static_cast<T>(rest)...};
    for (int part = 0; part < N; ++part) (*this)[part] = given[part];
  }
  T& operator[](size_t part) { return reinterpret_cast<T*>(this)[part]; }
  const T& operator[](size_t part) const { return reinterpret_cast<const T*>(this)[part]; }

  [[nodiscard]] Vec<T, 2> xy() const { return {this->x, this->y}; }
  [[nodiscard]] Vec<T, 2> yx() const { return {this->y, this->x}; }
  [[nodiscard]] Vec<T, 2> xz() const { return {this->x, this->z}; }
  [[nodiscard]] Vec<T, 3> xyz() const { return {this->x, this->y, this->z}; }

  template <typename Result, typename Op>
  static Vec<Result, N> Each(const Vec& left, const Vec& right, const Op& op) {
    Vec<Result, N> made;
    for (int part = 0; part < N; ++part) made[part] = static_cast<Result>(op(left[part], right[part]));
    return made;
  }
  friend Vec operator+(const Vec& a, const Vec& b) { return Each<T>(a, b, [](T l, T r) { return l + r; }); }
  friend Vec operator-(const Vec& a, const Vec& b) { return Each<T>(a, b, [](T l, T r) { return l - r; }); }
  friend Vec operator*(const Vec& a, const Vec& b) { return Each<T>(a, b, [](T l, T r) { return l * r; }); }
  friend Vec operator/(const Vec& a, const Vec& b) { return Each<T>(a, b, [](T l, T r) { return l / r; }); }
  friend Vec operator&(const Vec& a, const Vec& b) { return Each<T>(a, b, [](T l, T r) { return l & r; }); }
  friend Vec operator~(const Vec& a) { return Each<T>(a, a, [](T l, T) { return ~l; }); }
  friend Vec<bool, N> operator==(const Vec& a, const Vec& b) { return Each<bool>(a, b, [](T l, T r) { return l == r; }); }
  friend Vec<bool, N> operator<(const Vec& a, const Vec& b) { return Each<bool>(a, b, [](T l, T r) { return l < r; }); }
  friend Vec<bool, N> operator>(const Vec& a, const Vec& b) { return Each<bool>(a, b, [](T l, T r) { return l > r; }); }
  friend Vec<bool, N> operator<=(const Vec& a, const Vec& b) { return Each<bool>(a, b, [](T l, T r) { return l <= r; }); }
  Vec& operator+=(const Vec& other) { return *this = *this + other; }
};
using uint2 = Vec<uint, 2>;
using uint3 = Vec<uint, 3>;
using uint4 = Vec<uint, 4>;
using float2 = Vec<float, 2>;
using float3 = Vec<float, 3>;
using float4 = Vec<float, 4>;

struct float1 {
  float x = 0.f;
  operator float() const { return x; }
  [[nodiscard]] float4 xxxx() const { return {x, x, x, x}; }
};

template <int N>
bool any(const Vec<bool, N>& of) {
  bool found = false;
  for (int part = 0; part < N; ++part) found = found || of[part];
  return found;
}
template <int N>
bool all(const Vec<bool, N>& of) {
  bool every = true;
  for (int part = 0; part < N; ++part) every = every && of[part];
  return every;
}
template <int N>
Vec<bool, N> isfinite(const Vec<float, N>& of) {
  Vec<bool, N> made;
  for (int part = 0; part < N; ++part) made[part] = std::isfinite(of[part]);
  return made;
}
template <int N>
Vec<float, N> asfloat(const Vec<uint, N>& bits) {
  Vec<float, N> made;
  for (int part = 0; part < N; ++part) made[part] = std::bit_cast<float>(bits[part]);
  return made;
}
inline float1 asfloat(uint bits) { return {std::bit_cast<float>(bits)}; }
template <int N>
Vec<float, N> abs(const Vec<float, N>& of) {
  return Vec<float, N>::template Each<float>(of, of, [](float value, float) { return std::fabs(value); });
}
template <typename T, int N>
Vec<T, N> min(const Vec<T, N>& a, const Vec<T, N>& b) {
  return Vec<T, N>::template Each<T>(a, b, [](T l, T r) { return (r < l) ? r : l; });
}
template <typename T, int N>
Vec<T, N> max(const Vec<T, N>& a, const Vec<T, N>& b) {
  return Vec<T, N>::template Each<T>(a, b, [](T l, T r) { return (l < r) ? r : l; });
}
inline uint min(uint a, uint b) { return (b < a) ? b : a; }
inline float max(float a, float b) { return (a < b) ? b : a; }
inline uint clamp(uint value, uint low, uint high) { return std::clamp(value, low, high); }
inline uint countbits(uint bits) { return static_cast<uint>(std::popcount(bits)); }
inline float dot(const float4& a, const float4& b) { return (a.x * b.x) + (a.y * b.y) + (a.z * b.z) + (a.w * b.w); }

// A raw buffer. Past its end a load is 0 and a store is counted: on the card it would be somebody else's memory.
struct RWByteAddressBuffer {
  std::shared_ptr<std::vector<uint>> words = std::make_shared<std::vector<uint>>();
  std::shared_ptr<std::atomic<uint>> outside = std::make_shared<std::atomic<uint>>(0);

  template <int N>
  [[nodiscard]] Vec<uint, N> LoadParts(uint offset) const {
    Vec<uint, N> made;
    for (int part = 0; part < N; ++part) made[part] = Load(offset + (static_cast<uint>(part) * 4u));
    return made;
  }
  template <int N>
  void StoreParts(uint offset, const Vec<uint, N>& value) {
    for (int part = 0; part < N; ++part) Store(offset + (static_cast<uint>(part) * 4u), value[part]);
  }
  [[nodiscard]] uint Load(uint offset) const { return (offset / 4 < words->size()) ? (*words)[offset / 4] : 0u; }
  void Store(uint offset, uint value) {
    if (offset / 4 < words->size()) {
      (*words)[offset / 4] = value;
    } else {
      ++*outside;
    }
  }
  [[nodiscard]] uint2 Load2(uint offset) const { return LoadParts<2>(offset); }
  [[nodiscard]] uint3 Load3(uint offset) const { return LoadParts<3>(offset); }
  [[nodiscard]] uint4 Load4(uint offset) const { return LoadParts<4>(offset); }
  void Store2(uint offset, const uint2& value) { StoreParts<2>(offset, value); }
  void Store4(uint offset, const uint4& value) { StoreParts<4>(offset, value); }
  void InterlockedAdd(uint offset, uint value) {
    if (offset / 4 < words->size()) {
      std::atomic_ref((*words)[offset / 4]).fetch_add(value);
    } else {
      ++*outside;
    }
  }
};
using ByteAddressBuffer = RWByteAddressBuffer;

template <typename T>
struct Buffer {
  std::vector<T> texels;
  const T& operator[](uint index) const { return texels[index]; }
};
template <typename T>
struct RWTexture2D {
  uint width = 0;
  std::vector<T> texels;
  T& operator[](const uint2& at) { return texels[(size_t{at.y} * width) + at.x]; }
};

inline thread_local std::barrier<>* group_barrier = nullptr;
inline void GroupMemoryBarrierWithGroupSync() { group_barrier->arrive_and_wait(); }

// `threads` of one group, all at once.
template <typename Main>
void RunGroup(uint threads, const Main& main) {
  std::barrier<> barrier(threads);
  std::vector<std::jthread> running;
  for (uint thread = 0; thread < threads; ++thread) {
    running.emplace_back([&, thread] {
      group_barrier = &barrier;
      main(thread);
      barrier.arrive_and_drop();
    });
  }
}

}  // namespace hlsl
