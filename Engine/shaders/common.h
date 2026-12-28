#pragma once
#ifndef SOLIS_COMMON_H
#define SOLIS_COMMON_H
#include "hash.h"
#include "bindless.h"

// Workaround for https://github.com/microsoft/DirectXShaderCompiler/issues/7740
#ifdef VULKAN
	#define DECLARE_COHERENT_RW_STRUCTURED_BUFFER(name, type, id) \
		[[vk::binding(0, 1)]] globallycoherent RWStructuredBuffer<type> name##_coherent[] : register(u0); \
		static globallycoherent RWStructuredBuffer<type> name = name##_coherent[id];
	#define DECLARE_COHERENT_RW_BYTE_ADDRESS_BUFFER(name, id) \
		[[vk::binding(0, 1)]] globallycoherent RWByteAddressBuffer name##_coherent[] : register(u0); \
		static globallycoherent RWByteAddressBuffer name = name##_coherent[id];
#elif defined(DX12_SM62_BINDLESS)
	#define DECLARE_COHERENT_RW_STRUCTURED_BUFFER(name, type, id) \
		globallycoherent RWStructuredBuffer<type> name = BINDLESS_COHERENT_RWSB(type, id);
	#define DECLARE_COHERENT_RW_BYTE_ADDRESS_BUFFER(name, id) \
		globallycoherent RWByteAddressBuffer name = BINDLESS_COHERENT_RWBAB(id);
#else
	#define DECLARE_COHERENT_RW_STRUCTURED_BUFFER(name, type, id) \
		static globallycoherent RWStructuredBuffer<type> name = ResourceDescriptorHeap[id];
	#define DECLARE_COHERENT_RW_BYTE_ADDRESS_BUFFER(name, id) \
		static globallycoherent RWByteAddressBuffer name = ResourceDescriptorHeap[id];
#endif

// Constants
#define PI 3.14159265359
#define PI2 (2 * PI)
#define Epsilon 0.00001

uint divideRoundUp(uint numerator, uint denominator)
{
	return (numerator + denominator - 1) / denominator;
}

float min3(float3 value)
{
	return min(value.x, min(value.y, value.z));
}

float max3(float3 value)
{
	return max(value.x, max(value.y, value.z));
}

struct TraversalItem
{
	uint instance_id;
	// bit 0: isGroup
	// NODE:
	// bits 1-26 : childOffset (26 bits)
	// bits 27-31 : childCountMinusOne (5 bits, up to 32 children)
	// GROUP:
	// bits 1-23 : groupIndex (23 bits)
	// bits 24-31 : clusterCountMinusOne (8 bits, up to 256 clusters)
	uint packed;

	bool isGroup() { return (packed & 1u) != 0u; }
	uint getNodeChildOffset() { return (packed >> 1u) & 0x3FFFFFFu; }
	uint getNodeChildCount() { return ((packed >> 27u) & 0x1Fu) + 1u; }
	uint getGroupIndex() { return (packed >> 1u) & 0x7FFFFFu; }
	uint getGroupClusterCount() { return ((packed >> 24u) & 0xFFu) + 1u; }
	uint getSubCount() { return isGroup() ? getGroupClusterCount() : getNodeChildCount(); }
};
BINDLESS_SB_DECL(TraversalItem, 38)
BINDLESS_RWSB_DECL(TraversalItem, 53)
BINDLESS_COHERENT_RWSB_DECL(TraversalItem, 58)

uint packNodeItem(uint child_offset, uint child_count)
{
	return ((child_count - 1u) & 0x1Fu) << 27u | (child_offset & 0x3FFFFFFu) << 1u;
}
uint packGroupItem(uint group_index, uint cluster_count)
{
	return (((cluster_count - 1u) & 0xFFu) << 24u) | ((group_index & 0x7FFFFFu) << 1u) | 1u;
}

struct TraversalCtrl
{
	int task_counter; // pending tasks; increase on append task, decrease on consume
	uint read_counter; // next slot to read
	uint write_counter; // next slot to write
	uint pad;
};
BINDLESS_SB_DECL(TraversalCtrl, 39)
BINDLESS_RWSB_DECL(TraversalCtrl, 54)
BINDLESS_COHERENT_RWSB_DECL(TraversalCtrl, 59)

float random(float2 uv)
{
	return frac(sin(dot(uv, float2(12.9898, 78.233))) * 43758.5453);
}

float2x2 get2DRotationMatrix(float aSin, float aCos)
{
	return float2x2(
		aCos, -aSin,
		aSin, aCos
	);
}

struct DDGICascade
{
	float4 min;
	float4 spacing;
};

struct DDGIVolume
{
	float3 origin;
	float pad0;
	int4 size; // cascade size (xyz), probes in cascade (w)
	float3 spacing;
	float pad2;
	float use_relocation;
	float use_classification;
	uint cascades_count;
	DDGICascade cascades[5];
	uint rays_per_probe;
};

cbuffer FrameConstants : register(b32) {
	float time;
	uint frame;
	float sky_intensity;
	float camera_exposure;
	uint lights_buffer_id;
	uint old_lights_buffer_id;
	uint light_index_mapping_buffer_id;
	uint lights_count;
	uint global_index_buffer_id;
	uint global_meshlets_geometry_buffer_id;
	uint global_meshlets_lod_groups_buffer_id;
	uint global_lod_nodes_buffer_id;
	uint materials_buffer_id;
	uint instances_buffer_id;
	uint meshes_buffer_id;
	uint tlas_id;
	uint lines_gpu_buffer_id;
	uint soft_shadows;
	uint pick_buffer_id;
	uint2 pick_pixel;
	DDGIVolume ddgi_volume;
};

cbuffer PassConstants : register(b33) {
	float4x4 view;
	float4x4 iview;
	float4x4 projection;
	float4x4 iprojection;
	float4x4 projection_unjittered;
	float4x4 view_projection;
	float4x4 view_projection_unjittered;
	float4x4 old_view;
	float4x4 old_iview;
	float4x4 old_iprojection;
	float4x4 old_projection_unjittered;
	float4x4 old_view_projection_unjittered;
	float4 camera_position;
	float4 old_camera_position;
	float4 render_resolution; // (width, height, 1/width, 1/height)
	float4 output_resolution; // (width, height, 1/width, 1/height)
	float2 jitter;
	float2 old_jitter;
	float z_near;
	float z_far;
	float upscale_factor;
};

struct DrawIndexedIndirect
{
	uint index_count_per_instance;
	uint instance_count;
	uint start_index_location;
	uint base_vertex_location;
	uint start_instance_location;
};
BINDLESS_SB_DECL(DrawIndexedIndirect, 41)
BINDLESS_RWSB_DECL(DrawIndexedIndirect, 56)

struct DrawIndirect
{
	uint vertex_count_per_instance;
	uint instance_count;
	uint first_vertex;
	uint first_instance;
};
BINDLESS_SB_DECL(DrawIndirect, 40)
BINDLESS_RWSB_DECL(DrawIndirect, 55)

struct DispatchIndirect
{
	uint3 group;
};
BINDLESS_SB_DECL(DispatchIndirect, 42)
BINDLESS_RWSB_DECL(DispatchIndirect, 57)

struct Material
{
	float4 albedo;
	uint albedo_tex_id;
	uint metalness_tex_id;
	uint roughness_tex_id;
	uint specular_tex_id;
	float4 shading;
	float4 emissive;
	uint normal_tex_id;
	uint emissive_tex_id;
	uint alpha_tex_id;
	float alpha_cutoff;
	uint flags;
	uint3 pad;
};
BINDLESS_SB_DECL(Material, 32)

#define MATERIAL_FLAG_TWO_SIDED 1u << 0
#define MATERIAL_FLAG_DECAL 1u << 1
#define MATERIAL_FLAG_DECAL_WRITE_ALBEDO 1u << 2
#define MATERIAL_FLAG_DECAL_WRITE_SHADING 1u << 3

#define INSTANCE_FLAG_INVALID 0x1

struct Instance
{
	float4x4 world_transform;
	float4x4 iworld_transform;
	float4x4 old_world_transform;

	float4 bound_sphere;
	float4 bound_center;
	float4 bound_extent;

	uint mesh_id;
	uint material_id;
	uint flags;
	uint pass_mask; // pass mask in which this instance may be needed (calculated from material & component properties)
};
BINDLESS_SB_DECL(Instance, 33)

struct Mesh
{
	// Shared
	uint vertex_buffer_id;
	uint vertex_stride;
	uint positions_offset;
	uint normals_offset;
	uint tangents_offset;
	uint uvs_offset;
	uint attribute_flags;
	uint flags;

	// Traditional (non-meshleted)
	uint index_offset; // first index in global index buffer
	uint indices_count;

	// Meshleted
	uint meshlet_lod_groups_offset;
	uint page_table_offset; // first page of the mesh in the global page table
	uint root_group_offset; // local lod_nodes index of the root node
	uint lod_nodes_offset; // offset in global lod_nodes buffer
	float position_scale; // quantized positions scaler
	uint root_page_address;
};
BINDLESS_SB_DECL(Mesh, 34)

#define MESH_ATTR_TANGENT (1u << 1)
#define MESH_ATTR_UV (1u << 2)
#define MESH_FLAG_MESHLET 0x1

Material getMaterial(uint index)
{
	return BINDLESS_SB(Material, materials_buffer_id)[index];
}

Instance getInstance(uint index)
{
	return BINDLESS_SB(Instance, instances_buffer_id)[index];
}

Mesh getMesh(uint index)
{
	return BINDLESS_SB(Mesh, meshes_buffer_id)[index];
}

Meshlet getMeshlet(uint meshlet_address)
{
	return BINDLESS_BAB(global_meshlets_geometry_buffer_id).Load<Meshlet>(meshlet_address);
}

template<typename T>
T GetMeshVertexData(uint buffer_index, uint buffer_offset, uint vertex_id, uint vertex_stride)
{
	return BINDLESS_BAB(buffer_index).Load<T>(vertex_stride * vertex_id + buffer_offset);
}

template<typename T>
T GetMeshVertexData(ByteAddressBuffer buffer, uint buffer_offset, uint vertex_id, uint vertex_stride)
{
	return buffer.Load<T>(vertex_stride * vertex_id + buffer_offset);
}

float3 getAxisScales(float4x4 transform)
{
	float3x3 axes = (float3x3)transpose(transform);
	return float3(length(axes[0]), length(axes[1]), length(axes[2]));
}

float3 transformNormalToWorld(float3 local_normal, float4x4 inverse_world_transform)
{
	return normalize(mul(local_normal, (float3x3)inverse_world_transform));
}

float3x3 getRotationMatrix(float4x4 transform)
{
	float3x3 axes = (float3x3)transpose(transform);
	float3 inverse_scale = rcp(max(getAxisScales(transform), Epsilon));
	axes[0] *= inverse_scale.x;
	axes[1] *= inverse_scale.y;
	axes[2] *= inverse_scale.z;
	return transpose(axes);
}

float3 Interpolate(float3 x0, float3 x1, float3 x2, float2 bary)
{
	return
		x0 * (1.0f - bary.x - bary.y) +
		x1 * bary.x +
		x2 * bary.y;
}

float2 Interpolate(float2 x0, float2 x1, float2 x2, float2 bary)
{
	return
		x0 * (1.0f - bary.x - bary.y) +
		x1 * bary.x +
		x2 * bary.y;
}

float2 unpackSnorm16x2(uint packed)
{
	return float2((int)(packed << 16) >> 16, (int)packed >> 16) / 32767.0;
}

// Default sign(0) = 0, this -1 or 1
float2 signNotZero(float2 v)
{
	return select(v >= 0.0, float2(1, 1), float2(-1, -1));
}

// Oct-decode two snorm floats to a unit float3.
float3 octDecode(float2 e)
{
	float3 n = float3(e, 1.0 - abs(e.x) - abs(e.y));
	if (n.z < 0.0)
		n.xy = (1.0 - abs(n.yx)) * signNotZero(n.xy);
	return normalize(n);
}

// Oct-encode a unit vector
float2 octEncode(float3 n)
{
	n /= abs(n.x) + abs(n.y) + abs(n.z);
	if (n.z < 0.0)
		n.xy = (1.0 - abs(n.yx)) * signNotZero(n.xy);
	return n.xy;
}

// Pack two 12 bit oct components in three unorm8 channels:
// Format:
// r: x high 8 bits
// g: x low 4 bits, y high 4 bits
// b: y low 8 bits
// a: free
#define OCT12_SCALE 2047.0

float3 packGBufferNormal(float3 normal)
{
	uint2 oct = uint2(round(octEncode(normal) * OCT12_SCALE + OCT12_SCALE));

	uint3 bytes;
	bytes.x = oct.x >> 4;
	bytes.y = ((oct.x & 0xF) << 4) | (oct.y >> 8);
	bytes.z = oct.y & 0xFF;
	return float3(bytes) / 255.0;
}

float3 unpackGBufferNormal(float3 packed_normal)
{
	uint3 bytes = uint3(round(packed_normal * 255.0));

	uint2 oct;
	oct.x = (bytes.x << 4) | (bytes.y >> 4);
	oct.y = ((bytes.y & 0xF) << 8) | bytes.z;
	return octDecode(float2(oct) / OCT12_SCALE - 1.0);
}

struct GpuLine {
	float4 position;
	float3 color;
};

void addLine(float3 p0, float3 p1, float3 color, bool screen_space = false)
{
	uint index;
	BINDLESS_RWBAB(lines_gpu_buffer_id).InterlockedAdd(0, 2, index);

	GpuLine vertex_1;
	GpuLine vertex_2;

	vertex_1.position = float4(p0, screen_space);
	vertex_1.color = color;

	vertex_2.position = float4(p1, screen_space);
	vertex_2.color = color;
	BINDLESS_RWBAB(lines_gpu_buffer_id).Store(4 + index * 2 * sizeof(GpuLine), vertex_1);
	BINDLESS_RWBAB(lines_gpu_buffer_id).Store(4 + (index * 2 + 1) * sizeof(GpuLine), vertex_2);
}

void writePickId(uint2 pixel, float depth, uint instance_id, uint depth_bias = 0)
{
	if (any(pixel != pick_pixel))
		return;

	uint depth16 = clamp(uint(saturate(depth) * 65534.0f) + 1u + depth_bias, 1u, 65535u);
	BINDLESS_RWBAB(pick_buffer_id).InterlockedMax(0, (depth16 << 16) | (instance_id & 0xFFFFu));
}

void addScreenQuad(float2 p0, float2 p1, float3 color)
{
	addLine(float3(p0.x, p0.y, 0), float3(p1.x, p0.y, 0), color, true);
	addLine(float3(p0.x, p1.y, 0), float3(p1.x, p1.y, 0), color, true);
	addLine(float3(p0.x, p0.y, 0), float3(p0.x, p1.y, 0), color, true);
	addLine(float3(p1.x, p0.y, 0), float3(p1.x, p1.y, 0), color, true);
}

void addBoundBox(float3 min, float3 max, float3 color)
{
	addLine(min, float3(max.x, min.y, min.z), color);
	addLine(min, float3(min.x, max.y, min.z), color);
	addLine(min, float3(min.x, min.y, max.z), color);

	addLine(max, float3(min.x, max.y, max.z), color);
	addLine(max, float3(max.x, min.y, max.z), color);
	addLine(max, float3(max.x, max.y, min.z), color);

	addLine(float3(min.x, max.y, min.z), float3(min.x, max.y, max.z), color);
	addLine(float3(min.x, max.y, min.z), float3(max.x, max.y, min.z), color);

	addLine(float3(max.x, max.y, min.z), float3(max.x, min.y, min.z), color);
	addLine(float3(max.x, min.y, min.z), float3(max.x, min.y, max.z), color);

	addLine(float3(min.x, min.y, max.z), float3(max.x, min.y, max.z), color);
	addLine(float3(min.x, min.y, max.z), float3(min.x, max.y, max.z), color);
}

float2 getClipUV(float4 clip_position)
{
	return clip_position.xy / clip_position.w * float2(0.5, -0.5) + 0.5;
}

float2 getScreenUV(float4x4 projection_matrix, float3 position)
{
	return getClipUV(mul(projection_matrix, float4(position, 1.0)));
}

// Convert viewport coordinates to view space position
float3 GetVSPosition(float2 uv, float hardware_depth)
{
	uv.y = 1.0f - uv.y;
	float4 clipPos = float4(uv * 2.0 - 1.0, hardware_depth, 1.0);
	float4 viewPos = mul(iprojection, clipPos);
	viewPos.xyz /= viewPos.w;
	return viewPos.xyz;
}

float3 GetVSPositionFromViewZ(float2 uv, float view_z)
{
	float3 ray = GetVSPosition(uv, 1.0);
	return ray / -ray.z * view_z;
}

float3 GetWSPosition(float2 uv, float hardware_depth, float4x4 view_projection_inverse)
{
	uv.y = 1.0f - uv.y;
	float4 clipPos = float4(uv * 2.0 - 1.0, hardware_depth, 1.0);
	float4 worldPos = mul(view_projection_inverse, clipPos);
	worldPos.xyz /= worldPos.w;
	return worldPos.xyz;
}

float3 GetWSPosition(float2 uv, float hardware_depth) {
	return GetWSPosition(uv, hardware_depth, mul(iview, iprojection));
}

// Convert hardware depth to linear depth
float NativeDepthToLinear(float2 uv, float hardware_depth) {
	return length(GetVSPosition(uv, hardware_depth));
}

float3x3 computeTBN(float3 normal, float4 tangent)
{
	float3 T = normalize(tangent.xyz);
	float3 B = cross(normal, T) * tangent.w;
	return float3x3(T, B, normal);
}

float3x3 computeTBN(float3 world_position, float3 normal, float2 uv)
{
	float3 dp1 = ddx(world_position);
	float3 dp2 = ddy(world_position);
	float2 duv1 = ddx(uv);
	float2 duv2 = ddy(uv);

	float3 dp2perp = cross(dp2, normal);
	float3 dp1perp = cross(normal, dp1);
	float3 tangent = dp2perp * duv1.x + dp1perp * duv2.x;
	float3 bitangent = dp2perp * duv1.y + dp1perp * duv2.y;

	tangent = normalize(tangent - dot(tangent, normal) * normal);
	float sign = dot(cross(normal, tangent), bitangent) < 0.0 ? -1.0 : 1.0;
	bitangent = cross(normal, tangent) * sign;
	return float3x3(-tangent, -bitangent, normal);
}

float3 applyNormalMap(float2 normal_map_rg, float3x3 tbn)
{
	// BC5(ATI2) and other formats may even dont have blue channel, reconstruct it.
	float2 normal_xy = normal_map_rg * 2.0 - 1.0;
	float3 normal = float3(normal_xy, sqrt(saturate(1.0 - dot(normal_xy, normal_xy))));
	return normalize(mul(normal, tbn));
}

// Compute tangent and bitangent from normal
void BuildOrthonormalBasis(float3 normal, out float3 tangent, out float3 bitangent)
{
	float3 up = abs(normal.z) < 0.999 ? float3(0, 0, 1) : float3(1, 0, 0);
	tangent = normalize(cross(up, normal));
	bitangent = normalize(cross(normal, tangent));
}

float3 TangentToWorld(float3 v_tangent, float3 tangent, float3 bitangent, float3 normal)
{
	return tangent * v_tangent.x + bitangent * v_tangent.y + normal * v_tangent.z;
}

// Perceptual luminance
float Luminance(float3 color)
{
	return dot(color, float3(0.2126, 0.7152, 0.0722));
}

float Average(float3 color)
{
	return (color.r + color.g + color.b) / 3.0;
}

float3 getSunDisk(float3 view_direction, float3 sun_direction, float3 sun_illuminance, float sun_angular_radius)
{
	float cos_radius = cos(sun_angular_radius);
	float disk = smoothstep(cos_radius, cos_radius + 0.00002, dot(view_direction, sun_direction));
	float solid_angle = PI * sun_angular_radius * sun_angular_radius;
	return (sun_illuminance / solid_angle) * disk;
}

// Converts cube face coordinates to a direction vector in world space
float3 GetCubemapNormal(float2 resolution, uint3 globalID) {
	float2 st = globalID.xy / resolution;
	float2 uv = 2.0 * float2(st.x, 1.0 - st.y) - 1.0;

	float3 normal = float3(0.0, 0.0, 0.0);

	// Determine the normal based on the face
	switch (globalID.z) {
		case 0: // +X face
			normal = float3(1.0, uv.y, -uv.x);
			break;
		case 1: // -X face
			normal = float3(-1.0, uv.y, uv.x);
			break;
		case 2: // +Y face
			normal = float3(uv.x, 1.0, -uv.y);
			break;
		case 3: // -Y face
			normal = float3(uv.x, -1.0, uv.y);
			break;
		case 4: // +Z face
			normal = float3(uv.x, uv.y, 1.0);
			break;
		case 5: // -Z face
			normal = float3(-uv.x, uv.y, -1.0);
			break;
	}

	return normalize(normal);
}

#define SRGB_FAST 0

// https://chilliant.blogspot.com/2012/08/srgb-approximations-for-hlsl.html?m=1
float4 SRGBToLinear(float4 srgb) {
	#if SRGB_FAST
		return float4(pow(srgb.rgb, 2.2), srgb.a);
	#else
		float3 low = srgb.rgb / 12.92;
		float3 high = pow((abs(srgb.rgb) + 0.055) / 1.055, 2.4);
		return float4(lerp(low, high, step(0.04045, srgb.rgb)), srgb.a);
	#endif
}

float3 LinearToSRGB(float3 l) {
	#if SRGB_FAST
		return pow(l.rgb, 1.0 / 2.2);
	#else
		float3 low = l.rgb * 12.92;
		float3 high = 1.055 * pow(abs(l.rgb), 1.0 / 2.4) - 0.055;
		return lerp(low, high, step(0.0031308, l.rgb));
	#endif
}

float4 LinearToSRGB(float4 l) {
	return float4(LinearToSRGB(l.rgb), l.a);
}
#endif

// Weights of the texels at offsets (0, 0), (1, 0), (0, 1), (1, 1)
float4 getBilinearWeights(float2 fraction)
{
	return float4(
		(1 - fraction.x) * (1 - fraction.y), fraction.x * (1 - fraction.y),
		(1 - fraction.x) * fraction.y, fraction.x * fraction.y
	);
}

struct CatmullRomSamples
{
	float2 position[5];
	float w[5];
};

// Reference: https://advances.realtimerendering.com/s2016/Filmic%20SMAA%20v7.pptx
CatmullRomSamples getCatmullRomSamples(float2 position)
{
	float2 texel_center = floor(position - 0.5) + 0.5;
	float2 f = position - texel_center;

	float2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f));
	float2 w1 = 1.0 + f * f * (-2.5 + 1.5 * f);
	float2 w2 = f * (0.5 + f * (2.0 - 1.5 * f));
	float2 w3 = f * f * (-0.5 + 0.5 * f);
	float2 w12 = w1 + w2;

	float2 position0 = texel_center - 1.0;
	float2 position3 = texel_center + 2.0;
	float2 position12 = texel_center + w2 / w12;

	CatmullRomSamples samples;
	samples.position[0] = float2(position12.x, position0.y);
	samples.w[0] = w12.x * w0.y;

	samples.position[1] = float2(position0.x, position12.y);
	samples.w[1] = w0.x * w12.y;
	samples.position[2] = float2(position12.x, position12.y);
	samples.w[2] = w12.x * w12.y;
	samples.position[3] = float2(position3.x, position12.y);
	samples.w[3] = w3.x * w12.y;

	samples.position[4] = float2(position12.x, position3.y);
	samples.w[4] = w12.x * w3.y;
	return samples;
}

// FAST noise is 128x128 with flipbook on Y
float2 sampleFastNoiseFloat2(Texture2D noise, uint2 pixel, bool temporal)
{
	uint2 noise_pixel = pixel & 127;
	if (temporal)
		 noise_pixel.y += (frame & 31) * 128;
	return noise[noise_pixel].xy;
}

float sampleFastNoiseFloat(Texture2D noise, uint2 pixel)
{
	return noise[pixel & 127].r;
}

// Interleaving

uint getCheckerboard(uint2 pixel)
{
	return (pixel.x + pixel.y) % 2;
}

// Which pixel of a 2x2 block to process this frame
uint getInterleavedIndex2x2(uint2 block)
{
	return (frame + getCheckerboard(block)) % 4;
}

static const int2 INTERLEAVED_OFFSETS_2X2[4] = {int2(0, 0), int2(1, 0), int2(1, 1), int2(0, 1)};

int2 getInterleavedPixel2x2(uint2 block, uint index)
{
	return int2(block) * 2 + INTERLEAVED_OFFSETS_2X2[index];
}

// Similarity

bool isSimilarDepth(float depth, float reference_depth, float tolerance)
{
	return abs(depth - reference_depth) < tolerance * reference_depth;
}

float getPlaneWeight(float3 position, float3 normal, float3 sample_position, float tolerance)
{
	float plane_distance = abs(dot(sample_position - position, normal));
	return saturate(1.0 - plane_distance / (tolerance * length(position)));
}

float getNormalWeight(float3 normal, float3 sample_normal)
{
	float cos_angle = saturate(dot(normal, sample_normal));
	return cos_angle * cos_angle;
}

// Statistics

// Weighted mean and standard deviation (https://en.wikipedia.org/wiki/Standard_deviation)
template<typename T>
struct Moments
{
	T sum;
	T squared_sum;
	float weight_sum;

	void add(T value, float weight)
	{
		sum += value * weight;
		squared_sum += value * value * weight;
		weight_sum += weight;
	}

	T getMean()
	{
		return sum / weight_sum;
	}

	T getStdDev()
	{
		T mean = getMean();
		return sqrt(max(squared_sum / weight_sum - mean * mean, (T)0));
	}

	T clampToDeviation(T value, float deviation_scale)
	{
		T mean = getMean();
		T window = deviation_scale * getStdDev();
		return clamp(value, mean - window, mean + window);
	}
};
