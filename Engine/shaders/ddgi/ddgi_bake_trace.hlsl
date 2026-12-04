#include "../common.h"
#include "../bindless.h"
#include "../lighting/lighting.h"
#include "ddgi_common.hlsl"

struct BakeBVHNode
{
	float3 aabb_min;
	uint left_or_first;
	float3 aabb_max;
	uint tri_count;
};
BINDLESS_SB_DECL(BakeBVHNode, 43)

struct BakeTriangle
{
	float4 v0_u0;
	float4 v1_u1;
	float4 v2_u2;
	float4 n0_v0;
	float4 n1_v1;
	float4 n2_v2;
	uint material_id;
	uint pad0;
	uint pad1;
	uint pad2;
};
BINDLESS_SB_DECL(BakeTriangle, 44)

cbuffer Constants : register(b1)
{
	uint output_buffer_id;
	uint environment_tex_id;
	uint probes_to_update_buffer_id;
	uint bvh_nodes_buffer_id;
	uint bvh_triangles_buffer_id;
	uint bvh_node_count;
	uint bake_bounce;
};

#define probes_to_update BINDLESS_BAB(probes_to_update_buffer_id)

float intersectAABB(float3 orig, float3 inv_dir, float3 box_min, float3 box_max, float max_t)
{
	float3 t0 = (box_min - orig) * inv_dir;
	float3 t1 = (box_max - orig) * inv_dir;
	float3 tmin_v = min(t0, t1);
	float3 tmax_v = max(t0, t1);
	float tmin = max(max(tmin_v.x, tmin_v.y), max(tmin_v.z, 0.0f));
	float tmax = min(min(tmax_v.x, tmax_v.y), min(tmax_v.z, max_t));
	return tmin <= tmax ? tmin : 1e30f;
}

bool intersectTriangle(float3 orig, float3 dir, BakeTriangle tri, float max_t, out float t_hit, out float2 bary)
{
	float3 v0 = tri.v0_u0.xyz;
	float3 e1 = tri.v1_u1.xyz - v0;
	float3 e2 = tri.v2_u2.xyz - v0;

	float3 p = cross(dir, e2);
	float det = dot(e1, p);
	if (abs(det) < 1e-7f)
	{
		t_hit = 0.0f;
		bary = float2(0.0f, 0.0f);
		return false;
	}

	float inv_det = rcp(det);
	float3 s = orig - v0;
	float u = dot(s, p) * inv_det;
	if (u < 0.0f || u > 1.0f)
	{
		t_hit = 0.0f;
		bary = float2(0.0f, 0.0f);
		return false;
	}

	float3 q = cross(s, e1);
	float v = dot(dir, q) * inv_det;
	if (v < 0.0f || u + v > 1.0f)
	{
		t_hit = 0.0f;
		bary = float2(0.0f, 0.0f);
		return false;
	}

	float t = dot(e2, q) * inv_det;
	if (t <= 1e-4f || t >= max_t)
	{
		t_hit = 0.0f;
		bary = float2(0.0f, 0.0f);
		return false;
	}

	t_hit = t;
	bary = float2(u, v);
	return true;
}

bool TraceRayBVH(
	float3 orig,
	float3 dir,
	float max_t,
	StructuredBuffer<BakeBVHNode> nodes,
	StructuredBuffer<BakeTriangle> tris,
	out float hit_t,
	out uint hit_tri_idx,
	out float2 hit_bary)
{
	hit_t = max_t;
	hit_tri_idx = 0;
	hit_bary = float2(0.0f, 0.0f);
	if (bvh_node_count == 0)
		return false;

	float3 safe_dir = float3(
		abs(dir.x) < 1e-8f ? (dir.x >= 0.0f ? 1e-8f : -1e-8f) : dir.x,
		abs(dir.y) < 1e-8f ? (dir.y >= 0.0f ? 1e-8f : -1e-8f) : dir.y,
		abs(dir.z) < 1e-8f ? (dir.z >= 0.0f ? 1e-8f : -1e-8f) : dir.z);
	float3 inv_dir = rcp(safe_dir);

	if (intersectAABB(orig, inv_dir, nodes[0].aabb_min, nodes[0].aabb_max, hit_t) >= 1e29f)
		return false;

	bool found = false;
	uint stack[32];
	uint stack_ptr = 0;
	stack[stack_ptr++] = 0;

	while (stack_ptr > 0)
	{
		uint node_idx = stack[--stack_ptr];
		BakeBVHNode node = nodes[node_idx];

		if (node.tri_count > 0)
		{
			for (uint i = 0; i < node.tri_count; i++)
			{
				uint tri_idx = node.left_or_first + i;
				float t;
				float2 b;
				if (intersectTriangle(orig, dir, tris[tri_idx], hit_t, t, b))
				{
					hit_t = t;
					hit_tri_idx = tri_idx;
					hit_bary = b;
					found = true;
				}
			}
		} else
		{
			uint left_idx = node.left_or_first;
			uint right_idx = left_idx + 1;

			float d_left = intersectAABB(orig, inv_dir, nodes[left_idx].aabb_min, nodes[left_idx].aabb_max, hit_t);
			float d_right = intersectAABB(orig, inv_dir, nodes[right_idx].aabb_min, nodes[right_idx].aabb_max, hit_t);

			bool hit_left = d_left < hit_t;
			bool hit_right = d_right < hit_t;

			if (hit_left && hit_right)
			{
				if (d_left < d_right)
				{
					if (stack_ptr < 32) stack[stack_ptr++] = right_idx;
					if (stack_ptr < 32) stack[stack_ptr++] = left_idx;
				} else
				{
					if (stack_ptr < 32) stack[stack_ptr++] = left_idx;
					if (stack_ptr < 32) stack[stack_ptr++] = right_idx;
				}
			} else if (hit_left)
			{
				if (stack_ptr < 32) stack[stack_ptr++] = left_idx;
			} else if (hit_right)
			{
				if (stack_ptr < 32) stack[stack_ptr++] = right_idx;
			}
		}
	}

	return found;
}

bool TraceShadowRayBVH(
	float3 orig,
	float3 dir,
	float max_t,
	StructuredBuffer<BakeBVHNode> nodes,
	StructuredBuffer<BakeTriangle> tris)
{
	if (bvh_node_count == 0)
		return false;

	float3 safe_dir = float3(
		abs(dir.x) < 1e-8f ? (dir.x >= 0.0f ? 1e-8f : -1e-8f) : dir.x,
		abs(dir.y) < 1e-8f ? (dir.y >= 0.0f ? 1e-8f : -1e-8f) : dir.y,
		abs(dir.z) < 1e-8f ? (dir.z >= 0.0f ? 1e-8f : -1e-8f) : dir.z);
	float3 inv_dir = rcp(safe_dir);

	if (intersectAABB(orig, inv_dir, nodes[0].aabb_min, nodes[0].aabb_max, max_t) >= 1e29f)
		return false;

	uint stack[32];
	uint stack_ptr = 0;
	stack[stack_ptr++] = 0;

	while (stack_ptr > 0)
	{
		uint node_idx = stack[--stack_ptr];
		BakeBVHNode node = nodes[node_idx];

		if (node.tri_count > 0)
		{
			for (uint i = 0; i < node.tri_count; i++)
			{
				uint tri_idx = node.left_or_first + i;
				float t;
				float2 b;
				if (intersectTriangle(orig, dir, tris[tri_idx], max_t, t, b))
					return true;
			}
		} else
		{
			uint left_idx = node.left_or_first;
			uint right_idx = left_idx + 1;

			if (intersectAABB(orig, inv_dir, nodes[left_idx].aabb_min, nodes[left_idx].aabb_max, max_t) < max_t && stack_ptr < 32)
				stack[stack_ptr++] = left_idx;
			if (intersectAABB(orig, inv_dir, nodes[right_idx].aabb_min, nodes[right_idx].aabb_max, max_t) < max_t && stack_ptr < 32)
				stack[stack_ptr++] = right_idx;
		}
	}

	return false;
}

[numthreads(64, 1, 1)]
void CS_BakeTraceRays(uint3 dispatch_thread_id : SV_DispatchThreadID)
{
	uint ray_index = dispatch_thread_id.x;

	DDGIVolume volume = ddgi_volume;
	if (ray_index >= volume.rays_per_probe)
		return;

	uint probe_id = probes_to_update.Load(dispatch_thread_id.y * 4);

	uint cascade_id = GetProbeCascade(volume, probe_id);
	uint3 probe_coords = GetProbeGridCoords(volume, probe_id);
	float3 probe_position = GetProbeTracePosition(volume, probe_coords, cascade_id);
	float3 ray_direction = GetProbeRayDirection(ray_index, volume);

	uint ray_data_index = GetRayDataIndex(dispatch_thread_id.y, ray_index, volume);
	RWStructuredBuffer<float4> ray_data = BINDLESS_RWSB_FLOAT4(output_buffer_id);

	StructuredBuffer<BakeBVHNode> nodes = BINDLESS_SB(BakeBVHNode, bvh_nodes_buffer_id);
	StructuredBuffer<BakeTriangle> tris = BINDLESS_SB(BakeTriangle, bvh_triangles_buffer_id);

	float hit_distance = 10000.0f;
	uint hit_tri_idx = 0;
	float2 hit_bary = float2(0.0f, 0.0f);

	if (!TraceRayBVH(probe_position, ray_direction, 10000.0f, nodes, tris, hit_distance, hit_tri_idx, hit_bary))
	{
		float3 environment = 0;
		if (environment_tex_id != 0)
		{
			TextureCube environment_tex = BINDLESS_TEXCUBE(environment_tex_id);
			environment = environment_tex.SampleLevel(linear_clamp_sampler, ray_direction, 0).rgb * sky_intensity;
		}
		ray_data[ray_data_index] = float4(environment, MISS_DISTANCE);
		return;
	}

	BakeTriangle tri = tris[hit_tri_idx];
	float w = 1.0f - hit_bary.x - hit_bary.y;

	float3 position = tri.v0_u0.xyz * w + tri.v1_u1.xyz * hit_bary.x + tri.v2_u2.xyz * hit_bary.y;
	float3 normal = normalize(tri.n0_v0.xyz * w + tri.n1_v1.xyz * hit_bary.x + tri.n2_v2.xyz * hit_bary.y);
	float2 uv = float2(
		tri.v0_u0.w * w + tri.v1_u1.w * hit_bary.x + tri.v2_u2.w * hit_bary.y,
		tri.n0_v0.w * w + tri.n1_v1.w * hit_bary.x + tri.n2_v2.w * hit_bary.y);

	Material material = getMaterial(tri.material_id);
	bool is_two_sided = (material.flags & MATERIAL_FLAG_TWO_SIDED) != 0;

	if (dot(normal, ray_direction) > 0.0f)
	{
		if (!is_two_sided)
		{
			ray_data[ray_data_index] = float4(0, 0, 0, -hit_distance * BACKFACE_DISTANCE_SCALE);
			return;
		}
		normal = -normal;
	}

	float3 albedo = material.albedo.rgb;
	if (material.albedo_tex_id > 0)
		albedo *= SampleTextureLevel(material.albedo_tex_id, uv, 0).rgb;
	float metalness = material.shading.r;
	if (material.metalness_tex_id > 0)
		metalness *= SampleTextureLevel(material.metalness_tex_id, uv, 0).b;
	float3 diffuse_color = albedo * (1.0f - metalness);

	float3 diffuse = LambertDiffuse(diffuse_color);
	float3 shadow_origin = position + normal * 0.01f;

	float3 radiance = material.emissive.rgb;
	if (material.emissive_tex_id > 0)
		radiance *= SampleTextureLevel(material.emissive_tex_id, uv, 0).rgb;

	for (uint light_index = 0; light_index < lights_count; light_index++)
	{
		Light light = getLight(light_index);
		float3 L;
		float attenuation = getLightAttenuation(light, position, L);
		float NdotL = saturate(dot(normal, L));
		if (attenuation * NdotL <= 0.0f)
			continue;

		float max_dist = light.type == LIGHT_TYPE_DIRECTIONAL ? 10000.0f : distance(light.position.xyz, position);
		if (TraceShadowRayBVH(shadow_origin, L, max_dist, nodes, tris))
			continue;

		radiance += diffuse * NdotL * attenuation * light.radiance.rgb;
	}

	if (bake_bounce > 0)
	{
		float volume_weight = GetVolumeWeight(position, volume);
		if (volume_weight > 0.0f)
		{
			uint bounce_cascade_id;
			float cascade_weight = GetCascadeWeight(position, volume, bounce_cascade_id);
			if (hash13(float3(ray_index, probe_id, float(bake_bounce))) > cascade_weight)
				bounce_cascade_id++;

			float3 cascade_spacing = volume.cascades[bounce_cascade_id].spacing.xyz;
			float spacing = min(cascade_spacing.x, min(cascade_spacing.y, cascade_spacing.z));
			float3 surface_bias = -ray_direction * min(0.1f * spacing, hit_distance * 0.5f);

			float3 irradiance = SampleIrradiance(position, normal, surface_bias, volume, bounce_cascade_id);
			radiance += (min(diffuse_color, 0.9f) / PI) * irradiance * volume_weight;
		}
	}

	ray_data[ray_data_index] = float4(radiance, hit_distance);
}
