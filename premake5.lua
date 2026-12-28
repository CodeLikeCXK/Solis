workspace "Solis"
	platforms { "x64", "ARM64" }
	startproject "Engine"

	configurations
	{
		"Debug",
		"Fast Debug",
		"Release"
	}

	multiprocessorcompile "On"

	filter "platforms:x64"
		architecture "x64"

	filter "platforms:ARM64"
		architecture "ARM64"
		editandcontinue "Off"
		debugformat "c7"

	filter {}

outputdir = "%{cfg.buildcfg}-%{cfg.system}-%{cfg.architecture}"

VULKAN_SDK = os.getenv("VULKAN_SDK") or ""

IncludeDir = {}
IncludeDir["EABase"] = "vendor/EABase/include/Common"
IncludeDir["EASTL"] = "vendor/EASTL/include"
IncludeDir["GLFW"] = "vendor/GLFW/include"
IncludeDir["GLM"] = "vendor/glm"
IncludeDir["Vulkan"] = "%{VULKAN_SDK}/include"
-- Preview version of Agility SDK works only with developer mode
IS_DEVELOPER_MODE = string.byte(os.getWindowsRegistry("HKLM:SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\AppModelUnlock\\AllowDevelopmentWithoutDevLicense") or "\0") == 1
IncludeDir["DirectX"] = IS_DEVELOPER_MODE and "vendor/directx_preview/include" or "vendor/directx/include"
IncludeDir["SpdLog"] = "vendor/SpdLog/include"
IncludeDir["Assimp"] = "vendor/Assimp/include"
IncludeDir["CGLTF"] = "vendor/cgltf"
IncludeDir["Meshoptimizer"] = "vendor/meshoptimizer/src"
IncludeDir["MeshoptimizerDemo"] = "vendor/meshoptimizer/demo"
IncludeDir["STB_IMAGE"] = "vendor/stb"
IncludeDir["TinyEXR"] = "vendor/tinyexr"
IncludeDir["Nlohmann"] = "vendor/nlohmann"
IncludeDir["ImGui"] = "vendor/imgui"
IncludeDir["ImGuizmo"] = "vendor/imguizmo"
IncludeDir["YamlCpp"] = "vendor/yaml-cpp/include"
IncludeDir["Entt"] = "vendor/entt/include"
IncludeDir["PhysX"] = "vendor/physx/physx/include"
IncludeDir["SPIRV_Reflect"] = "vendor/spirv-reflect"
IncludeDir["Tracy"] = "vendor/tracy"
IncludeDir["WinPixRuntime"] = "vendor/WinPixEventRuntime"
IncludeDir["Compressonator"] = "vendor/Compressonator/include"
IncludeDir["Streamline"] = "vendor/streamline/include"
IncludeDir["Rtxdi"] = "vendor/rtxdi/Include"
IncludeDir["Nrd"] = "vendor/nrd/Include"
IncludeDir["MathLib"] = "vendor/MathLib"
IncludeDir["ShaderMake"] = "vendor/ShaderMake"

-- NRD does it using cmake
io.writefile("vendor/nrd/Shaders/NRDConfig.hlsli", [[
	#define NRD_NORMAL_ENCODING 3
	#define NRD_ROUGHNESS_ENCODING 1
	#define NRD_SUPPORTS_VIEWPORT_OFFSET 0
	#define NRD_SUPPORTS_CHECKERBOARD 1
	#define NRD_SUPPORTS_HISTORY_CONFIDENCE 1
	#define NRD_SUPPORTS_DISOCCLUSION_THRESHOLD_MIX 1
	#define NRD_SUPPORTS_ANTIFIREFLY 1
	#define REBLUR_PERFORMANCE_MODE 0
]])

LibDir = {}
LibDir["Vulkan"] = "%{VULKAN_SDK}/Lib"
LibDir["Compressonator"] = "vendor/Compressonator/lib/bin/x64"

group "Dependencies"
include "vendor/EASTL"
include "vendor/GLFW"
include "vendor/Assimp"
include "vendor/premake/premake-meshoptimizer.lua"
include "vendor/ImGui"
include "vendor/ImGuizmo"
include "vendor/yaml-cpp"
include "vendor/premake/premake-physx.lua"
group ""

function copy_file_to_target_dir(from_dir, folder, name)
	postbuildcommands
	{
		string.format("{ECHO} Copying %s/%s to $(targetdir)%s%s", from_dir, name, folder, name),
		string.format('if not exist "$(targetdir)%s" mkdir "$(targetdir)%s"', folder, folder),
		string.format("{COPYFILE} \"%s/%s\" \"$(targetdir)%s%s\"", from_dir, name, folder, name)
	}
end

function copy_dir_to_target_dir(from_dir, folder)
	postbuildcommands
	{
		string.format("{ECHO} Copying dir %s to $(targetdir)%s", from_dir, folder),
		string.format("{COPYDIR} \"%s\" \"$(targetdir)%s\"", from_dir, folder)
	}
end

project "Engine"
	location "Engine"
	kind "ConsoleApp"
	language "C++"
	cppdialect "C++17"
	staticruntime "on"

	targetdir ("bin/" .. outputdir .. "/%{prj.name}")
	objdir ("bin-int/" .. outputdir .. "/%{prj.name}")

	pchheader "pch.h"
	pchsource "Engine/src/pch.cpp"
	
	files
	{
		"%{prj.name}/src/**.h",
		"%{prj.name}/src/**.cpp",
		"%{IncludeDir.EASTL}/../**.natvis",
		"%{IncludeDir.YamlCpp}/../**.natvis",
		"%{IncludeDir.Entt}/../natvis/**.natvis",
		--"%{IncludeDir.SPIRV_Reflect}/spirv_reflect.c",
		"%{IncludeDir.SPIRV_Reflect}/spirv_reflect.cpp",
		"%{IncludeDir.Tracy}/TracyClient.cpp",
		"vendor/rtxdi/Source/**.cpp",
		"vendor/nrd/Source/**.cpp",
		"vendor/tinyexr/tinyexr.cpp",
	}

	includedirs
	{
		"Engine/src",
		"%{IncludeDir.EABase}",
		"%{IncludeDir.EASTL}",
		"%{IncludeDir.GLFW}",
		"%{IncludeDir.GLM}",
		"%{IncludeDir.Vulkan}",
		"%{IncludeDir.DirectX}",
		"%{IncludeDir.SpdLog}",
		"%{IncludeDir.Assimp}",
		"%{IncludeDir.CGLTF}",
		"%{IncludeDir.Meshoptimizer}",
		"%{IncludeDir.MeshoptimizerDemo}",
		"%{IncludeDir.STB_IMAGE}",
		"%{IncludeDir.TinyEXR}",
		"%{IncludeDir.Nlohmann}",
		"%{IncludeDir.ImGui}",
		"%{IncludeDir.ImGuizmo}",
		"%{IncludeDir.YamlCpp}",
		"%{IncludeDir.Entt}",
		"%{IncludeDir.PhysX}",
		"%{IncludeDir.SPIRV_Reflect}",
		"%{IncludeDir.Tracy}/tracy",
		"%{IncludeDir.WinPixRuntime}/include",
		"%{IncludeDir.Compressonator}",
		"%{IncludeDir.Streamline}",
		"%{IncludeDir.Rtxdi}",
		"%{IncludeDir.Nrd}",
		"%{IncludeDir.MathLib}",
		"%{IncludeDir.ShaderMake}",
	}

	libdirs
	{
		"%{LibDir.Compressonator}"
	}

	links
	{
		"EASTL",
		"GLFW",
		"d3d12.lib",
		"dxgi.lib",
		"dxguid.lib",
		"d3dcompiler.lib",
		"dxcompiler.lib",
		"Assimp",
		"Meshoptimizer",
		"ImGui",
		"ImGuizmo",
		"YamlCpp",
		"Dwmapi",
	}

	defines
	{
		"YAML_CPP_STATIC_DEFINE",
		"PX_PHYSX_STATIC_LIB"
	}

	filter "platforms:x64"
		defines
		{
			"SOLIS_ENABLE_VULKAN=1",
			"SOLIS_ENABLE_PHYSX=1",
			"SOLIS_ENABLE_COMPRESSONATOR=1",
			"SOLIS_ENABLE_PIX=1",
			"SOLIS_ENABLE_STREAMLINE=1",
			"SOLIS_ENABLE_AGILITY_SDK=1",
			"SOLIS_ENABLE_RTXDI=1"
		}
		libdirs
		{
			"%{IncludeDir.WinPixRuntime}/lib"
		}
		links
		{
			"%{LibDir.Vulkan}/vulkan-1.lib",
			"%{LibDir.Vulkan}/shaderc_shared.lib",
			"%{LibDir.Vulkan}/spirv-cross-c-shared.lib",
			"PhysX",
			"WinPixEventRuntime.lib",
		}

	filter "platforms:ARM64"
		defines
		{
			"SOLIS_ENABLE_VULKAN=0",
			"SOLIS_ENABLE_PHYSX=0",
			"SOLIS_ENABLE_COMPRESSONATOR=0",
			"SOLIS_ENABLE_PIX=0",
			"SOLIS_ENABLE_STREAMLINE=0",
			"SOLIS_ENABLE_AGILITY_SDK=0",
			"SOLIS_ENABLE_RTXDI=0"
		}
		removefiles
		{
			"%{prj.name}/src/RHI/Vulkan/**",
			"%{prj.name}/src/imgui/imgui_impl_vulkan.*",
			"%{prj.name}/src/RHI/StreamlineWrapper.*",
			"%{prj.name}/src/RHI/DLSSUpscaler.*",
			"%{prj.name}/src/RHI/DX12/DX12Streamline.*",
			"%{prj.name}/src/Renderers/RTXDIRenderer.*",
			"%{prj.name}/src/Renderers/NRDDenoiser.*",
			"%{IncludeDir.SPIRV_Reflect}/spirv_reflect.cpp",
			"vendor/rtxdi/Source/**",
			"vendor/nrd/Source/**",
		}

	filter {}

	if IS_DEVELOPER_MODE then
		defines { "D3D12_PREVIEW_SDK" }
	end

	filter "files:vendor/rtxdi/**.cpp"
		enablepch "Off"

	filter "files:vendor/nrd/**.cpp"
		enablepch "Off"
		defines
		{
			"NRD_EMBEDS_DXBC_SHADERS=0",
			"NRD_EMBEDS_DXIL_SHADERS=0",
			"NRD_EMBEDS_SPIRV_SHADERS=0",
			"NRD_SUPPORTS_VIEWPORT_OFFSET=0",
			"NRD_SUPPORTS_CHECKERBOARD=1",
			"NRD_SUPPORTS_HISTORY_CONFIDENCE=1",
			"NRD_SUPPORTS_DISOCCLUSION_THRESHOLD_MIX=1",
			"NRD_SUPPORTS_ANTIFIREFLY=1",
			"REBLUR_PERFORMANCE_MODE=0",
			"SPIRV_SREG_OFFSET=0",
			"SPIRV_BREG_OFFSET=2",
			"SPIRV_UREG_OFFSET=3",
			"SPIRV_TREG_OFFSET=20",
			"NOMINMAX",
			"_CRT_SECURE_NO_WARNINGS"
		}

	filter "files:vendor/tinyexr/**.cpp"
		enablepch "Off"

	filter { "system:windows", "platforms:x64" }
		systemversion "latest"
		-- Agility SDK
		copy_file_to_target_dir("%{wks.location}%{IncludeDir.DirectX}/../dlls/D3D12", "D3D12/", "D3D12Core.dll")
		copy_file_to_target_dir("%{wks.location}%{IncludeDir.DirectX}/../dlls/D3D12", "D3D12/", "D3D12Core.pdb")
		copy_file_to_target_dir("%{wks.location}%{IncludeDir.DirectX}/../dlls/D3D12", "D3D12/", "d3d12SDKLayers.dll")
		copy_file_to_target_dir("%{wks.location}%{IncludeDir.DirectX}/../dlls/D3D12", "D3D12/", "d3d12SDKLayers.pdb")
		-- WinPixRuntime
		copy_file_to_target_dir("%{wks.location}%{IncludeDir.WinPixRuntime}/dlls/", "/", "WinPixEventRuntime.dll")
		-- Streamline, optional
		if os.isdir("vendor/streamline/bin/x64/development") then
			filter { "system:windows", "platforms:x64", "configurations:not Release" }
				copy_dir_to_target_dir("%{wks.location}vendor/streamline/bin/x64/development", "NVStreamline/")
			filter { "system:windows", "platforms:x64", "configurations:Release" }
				copy_dir_to_target_dir("%{wks.location}vendor/streamline/bin/x64/production", "NVStreamline/")
			filter "system:windows"
		else
			print("Streamline binaries not found in vendor/streamline/bin/x64/development, DLSS will be unavailable")
		end

	filter { "system:windows", "platforms:ARM64" }
		systemversion "latest"
		copy_file_to_target_dir("C:/Program Files (x86)/Windows Kits/10/bin/10.0.26100.0/arm64", "/", "dxcompiler.dll")
		copy_file_to_target_dir("C:/Program Files (x86)/Windows Kits/10/bin/10.0.26100.0/arm64", "/", "dxil.dll")

	filter { "platforms:x64", "configurations:Debug" }
		editandcontinue "On"
		symbols "On"
		defines
		{
			"DEBUG",
			"_DEBUG"
		}
		links
		{
			"Compressonator_MTd.lib",
		}

	filter { "platforms:ARM64", "configurations:Debug" }
		editandcontinue "Off"
		symbols "On"
		defines
		{
			"DEBUG",
			"_DEBUG"
		}

	filter { "platforms:x64", "configurations:Fast Debug" }
		editandcontinue "Off"
		symbols "On"
		defines
		{
			"TRACY_ENABLE",
			"TRACY_ON_DEMAND"
		}
		links
		{
			"Compressonator_MTd.lib",
		}

	filter { "platforms:ARM64", "configurations:Fast Debug" }
		editandcontinue "Off"
		symbols "On"
		defines
		{
			"TRACY_ENABLE",
			"TRACY_ON_DEMAND"
		}

	filter { "platforms:x64", "configurations:Release" }
		optimize "On"
		defines
		{
			"TRACY_ENABLE",
			"TRACY_ON_DEMAND",
			"NDEBUG"
		}
		links
		{
			"Compressonator_MT.lib",
		}

	filter { "platforms:ARM64", "configurations:Release" }
		optimize "On"
		defines
		{
			"TRACY_ENABLE",
			"TRACY_ON_DEMAND",
			"NDEBUG"
		}

	filter {}
