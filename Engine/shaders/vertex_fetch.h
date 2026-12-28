#pragma once
#include "meshlet.h"

template<typename T>
T GetMeshVertexData(uint buffer_index, uint buffer_offset, uint vertex_id, uint vertex_stride)
{
	ByteAddressBuffer buffer = ResourceDescriptorHeap[buffer_index];
	return buffer.Load<T>(vertex_stride * vertex_id + buffer_offset);
}

struct VertexData
{
	float3 position;
	float3 normal; // Smoothed barycentric normal from model. Used for lighting
	float3 geometry_normal; // Real calculated geometry normal. Used for biasing
	float4 tangent; // xyz = direction, w = bitangent sign
	float2 uv;
};

VertexData GetVertexData(Mesh mesh, uint geometry_index, uint primitive_id, float2 bary)
{
	if (mesh.flags & MESH_FLAG_MESHLET)
	{
		Meshlet meshlet = getMeshlet(mesh.root_page_address + geometry_index * sizeof(Meshlet));
		uint vertices_address = mesh.root_page_address + unpackLocationOffset(meshlet.vertex_location);
		uint3 indices = loadMeshletTriangle(primitive_id, mesh.root_page_address + unpackLocationOffset(meshlet.triangle_location));
		RawVertexData vertex_0 = loadMeshletVertex(indices.x, meshlet, mesh, vertices_address);
		RawVertexData vertex_1 = loadMeshletVertex(indices.y, meshlet, mesh, vertices_address);
		RawVertexData vertex_2 = loadMeshletVertex(indices.z, meshlet, mesh, vertices_address);

		VertexData vertex;
		vertex.position = Interpolate(vertex_0.position, vertex_1.position, vertex_2.position, bary);
		vertex.normal = Interpolate(vertex_0.normal, vertex_1.normal, vertex_2.normal, bary);
		vertex.geometry_normal = normalize(cross(vertex_1.position - vertex_0.position, vertex_2.position - vertex_0.position));
		vertex.uv = Interpolate(vertex_0.uv, vertex_1.uv, vertex_2.uv, bary);
		vertex.tangent = float4(Interpolate(vertex_0.tangent.xyz, vertex_1.tangent.xyz, vertex_2.tangent.xyz, bary), vertex_0.tangent.w);
		return vertex;
	}

	uint index_0 = GetMeshVertexData<uint>(global_index_buffer_id, 0, mesh.index_offset + 3 * primitive_id, sizeof(uint));
	uint index_1 = GetMeshVertexData<uint>(global_index_buffer_id, 0, mesh.index_offset + 3 * primitive_id + 1, sizeof(uint));
	uint index_2 = GetMeshVertexData<uint>(global_index_buffer_id, 0, mesh.index_offset + 3 * primitive_id + 2, sizeof(uint));

	float3 pos_1 = GetMeshVertexData<float3>(mesh.vertex_buffer_id, mesh.positions_offset, index_0, mesh.vertex_stride);
	float3 pos_2 = GetMeshVertexData<float3>(mesh.vertex_buffer_id, mesh.positions_offset, index_1, mesh.vertex_stride);
	float3 pos_3 = GetMeshVertexData<float3>(mesh.vertex_buffer_id, mesh.positions_offset, index_2, mesh.vertex_stride);

	float3 normal_1 = GetMeshVertexData<float3>(mesh.vertex_buffer_id, mesh.normals_offset, index_0, mesh.vertex_stride);
	float3 normal_2 = GetMeshVertexData<float3>(mesh.vertex_buffer_id, mesh.normals_offset, index_1, mesh.vertex_stride);
	float3 normal_3 = GetMeshVertexData<float3>(mesh.vertex_buffer_id, mesh.normals_offset, index_2, mesh.vertex_stride);

	float2 uv_1 = GetMeshVertexData<float2>(mesh.vertex_buffer_id, mesh.uvs_offset, index_0, mesh.vertex_stride);
	float2 uv_2 = GetMeshVertexData<float2>(mesh.vertex_buffer_id, mesh.uvs_offset, index_1, mesh.vertex_stride);
	float2 uv_3 = GetMeshVertexData<float2>(mesh.vertex_buffer_id, mesh.uvs_offset, index_2, mesh.vertex_stride);

	VertexData vertex;
	vertex.position = Interpolate(pos_1, pos_2, pos_3, bary);
	vertex.normal = Interpolate(normal_1, normal_2, normal_3, bary);
	vertex.geometry_normal = normalize(cross(pos_2 - pos_1, pos_3 - pos_1));
	vertex.uv = Interpolate(uv_1, uv_2, uv_3, bary);

	float3 tangent_1 = GetMeshVertexData<float3>(mesh.vertex_buffer_id, mesh.tangents_offset, index_0, mesh.vertex_stride);
	float3 tangent_2 = GetMeshVertexData<float3>(mesh.vertex_buffer_id, mesh.tangents_offset, index_1, mesh.vertex_stride);
	float3 tangent_3 = GetMeshVertexData<float3>(mesh.vertex_buffer_id, mesh.tangents_offset, index_2, mesh.vertex_stride);
	float tangent_sign = GetMeshVertexData<float>(mesh.vertex_buffer_id, mesh.tangents_offset + 12, index_0, mesh.vertex_stride);
	vertex.tangent = float4(Interpolate(tangent_1, tangent_2, tangent_3, bary), tangent_sign);
	return vertex;
}
