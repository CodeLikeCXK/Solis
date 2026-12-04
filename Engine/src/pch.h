#pragma once

#ifndef SOLIS_ENABLE_VULKAN
#define SOLIS_ENABLE_VULKAN 1
#endif
#ifndef SOLIS_ENABLE_PHYSX
#define SOLIS_ENABLE_PHYSX 1
#endif
#ifndef SOLIS_ENABLE_COMPRESSONATOR
#define SOLIS_ENABLE_COMPRESSONATOR 1
#endif
#ifndef SOLIS_ENABLE_PIX
#define SOLIS_ENABLE_PIX 1
#endif
#ifndef SOLIS_ENABLE_STREAMLINE
#define SOLIS_ENABLE_STREAMLINE 1
#endif
#ifndef SOLIS_ENABLE_AGILITY_SDK
#define SOLIS_ENABLE_AGILITY_SDK 1
#endif
#ifndef SOLIS_ENABLE_RTXDI
#define SOLIS_ENABLE_RTXDI 1
#endif

#include <vector>
#include <unordered_map>
#include <unordered_set>
#include <optional>
#include <string>
#include <iostream>
#include <fstream>
#include <filesystem>
#include <memory>

#include <EASTL/span.h>
#include <EASTL/string.h>
#include <EASTL/queue.h>
#include <EASTL/array.h>
#include <EASTL/algorithm.h>
#include <EASTL/sort.h>
#include <EASTL/map.h>
#include <EASTL/fixed_vector.h>
#include <EASTL/fixed_map.h>
#include <EASTL/vector.h>
#include <EASTL/unordered_map.h>
#include <EASTL/unordered_set.h>
#include <EASTL/hash_set.h>
#include <EASTL/list.h>
#include <EASTL/optional.h>

#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <dwmapi.h>

#include "d3d12.h"
#include <D3Dcompiler.h>
#include <dxgi1_4.h>
#include <dxcapi.h>
#include <d3dx12/d3dx12.h>

#include <wrl.h>
using Microsoft::WRL::ComPtr;

#if SOLIS_ENABLE_VULKAN
#define GLFW_INCLUDE_VULKAN
#endif
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3.h>
#if SOLIS_ENABLE_VULKAN
#include "vulkan/vulkan.h"
#endif

#if defined(_M_ARM64)
#define GLM_FORCE_PURE
#else
#define GLM_FORCE_DEFAULT_ALIGNED_GENTYPES
#endif
#define GLM_ENABLE_EXPERIMENTAL
#define GLM_FORCE_RADIANS
#define GLM_FORCE_DEPTH_ZERO_TO_ONE
#include "glm/glm.hpp"
#include "glm/gtc/matrix_transform.hpp"
#include "glm/gtx/matrix_decompose.hpp"
#include "glm/gtx/euler_angles.hpp"
#include "glm/gtx/quaternion.hpp"
#include "glm/gtc/type_ptr.hpp"

#define YAML_CPP_DLL
#include "yaml-cpp/yaml.h"

#include "Core/Memory.h"
#include "Core/Log.h"

#include "Utils/StringUtils.h"

#define ENGINE_ASSERT(condition) do { if (!(condition)) { CORE_ERROR("ASSERT FAILED: {} ({}:{})", #condition, __FILE__, __LINE__); abort(); } } while (0)
#define ENGINE_ASSERT_MSG(condition, message) do { if (!(condition)) { CORE_ERROR("ASSERT FAILED: {} - {} ({}:{})", #condition, message, __FILE__, __LINE__); abort(); } } while (0)

template<typename T>
struct EnableEnumBits
{
	static constexpr bool enable = false;
};

template<typename T>
typename std::enable_if_t<EnableEnumBits<T>::enable, T> operator|(T lhs, T rhs) 
{
	return static_cast<T>(
		static_cast<std::underlying_type<T>::type>(lhs) |
		static_cast<std::underlying_type<T>::type>(rhs));
}

template<typename T>
typename std::enable_if_t<EnableEnumBits<T>::enable, T> operator&(T lhs, T rhs) 
{
	return static_cast<T>(
		static_cast<std::underlying_type<T>::type>(lhs) &
		static_cast<std::underlying_type<T>::type>(rhs));
}

template<typename T>
typename std::enable_if_t<EnableEnumBits<T>::enable, T> &operator|=(T &lhs, T rhs) 
{
	lhs = lhs | rhs;
	return lhs;
}

#define ALLOW_ENUM_BITS(type) template<> struct EnableEnumBits<type> { static constexpr bool enable = true; };

template<typename T>
inline constexpr bool hasAnyFlags(T value, T flags)
{
	return (static_cast<std::underlying_type_t<T>>(value) & static_cast<std::underlying_type_t<T>>(flags)) != 0;
}