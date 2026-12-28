#pragma once
#include "vertex_fetch.h"

#define RAY_TRACING_MASK_OPAQUE 1 << 0
#define RAY_TRACING_MASK_SHADOW 1 << 1
#define RAY_TRACING_MASK_DECAL 1 << 2

bool isAlphaClipped(uint instance_id, uint geometry_index, uint primitive_index, float2 barycentrics)
{
	Instance instance = getInstance(instance_id);
	Material material = getMaterial(instance.material_id);
	if (material.alpha_tex_id == 0)
		return false;

	float2 uv = GetVertexData(getMesh(instance.mesh_id), geometry_index, primitive_index, barycentrics).uv;
	return material.albedo.a * SampleTextureLevel(material.alpha_tex_id, uv, 0).a < material.alpha_cutoff;
}

bool traceVisibility(RayDesc ray, uint ray_flags = RAY_FLAG_NONE)
{
	RaytracingAccelerationStructure tlas = ResourceDescriptorHeap[tlas_id];
	RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> ray_query;
	ray_query.TraceRayInline(tlas, ray_flags, RAY_TRACING_MASK_SHADOW, ray);
	while (ray_query.Proceed())
	{
		if (!isAlphaClipped(ray_query.CandidateInstanceID(), ray_query.CandidateGeometryIndex(), ray_query.CandidatePrimitiveIndex(), ray_query.CandidateTriangleBarycentrics()))
			ray_query.CommitNonOpaqueTriangleHit();
	}
	return ray_query.CommittedStatus() == COMMITTED_NOTHING;
}
