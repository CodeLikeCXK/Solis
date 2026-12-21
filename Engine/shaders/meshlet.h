#pragma once
#include "common.h"

struct LODGroup
{
	float3 center;
	float radius;
	float error;

	uint meshlets_location;
	uint page_count; // the group may continue in the next pages
	uint meshlet_count;
};

struct LodNode
{
	float3 center;
	float radius;
	float error;

	uint group_index; // LODGroup index
	uint first_child; // local lod_nodes offset of first child
	uint child_count; // 0 for leaf
	uint meshlet_count; // meshlet count for its LODGroup
};

#define MOST_DETAILED_CLUSTER_GROUP_ID 0xFFFFFFFFu
#define MAX_STREAMING_REQUESTS 1024
struct Meshlet
{
	float3 bound_min;
	float3 bound_extent;

	uint group_id;
	uint refined_group_id; // group id of more detailed cluster group (with more triangles)

	// Location have page_id in it and offset inside page, so it needs to be unpacked
	uint vertex_location;
	uint triangle_location;

	uint packed_counts; // vertex_count (8) + triangle_count(8) + position_bits (4 + 4 + 4)

	uint getVertexCount()
	{
		return packed_counts & 0xFF;
	}

	uint getTriangleCount()
	{
		return (packed_counts >> 8) & 0xFF;
	}

	uint3 getPositionBits()
	{
		return uint3((packed_counts >> 16) & 0xF, (packed_counts >> 20) & 0xF, (packed_counts >> 24) & 0xF) + 1;
	}

	bool isMostDetailed()
	{
		return refined_group_id == MOST_DETAILED_CLUSTER_GROUP_ID;
	}
};

#define MESHLET_PAGE_SIZE_BITS 17
#define MESHLET_PAGE_SIZE (1u << MESHLET_PAGE_SIZE_BITS) // 128 KB
#define MESHLET_PAGE_NOT_RESIDENT 0xFFFFFFFFu

// Location of meshlet data: page << MESHLET_PAGE_SIZE_BITS | byte offset in the page
uint unpackLocationPage(uint location)
{
	return location >> MESHLET_PAGE_SIZE_BITS;
}

uint unpackLocationOffset(uint location)
{
	return location & (MESHLET_PAGE_SIZE - 1);
}

uint getPageAddress(ByteAddressBuffer page_table, uint page_table_offset, uint location)
{
	uint page_start_address = page_table.Load((page_table_offset + unpackLocationPage(location)) * 4);
	return page_start_address + unpackLocationOffset(location);
}

Meshlet getMeshlet(uint meshlet_address)
{
	ByteAddressBuffer geometry = ResourceDescriptorHeap[global_meshlets_geometry_buffer_id];
	return geometry.Load<Meshlet>(meshlet_address);
}

// Low 32 bits of 64 bit number (high:low) >> shift.
uint shiftRight64(uint high, uint low, uint shift)
{
	return shift == 0 ? low : (low >> shift) | (high << (32 - shift));
}

// Lowest bit_count bits of value
uint lowBits(uint value, uint bit_count)
{
	return value & ((1u << bit_count) - 1);
}

float3 loadMeshletPosition(uint vertex_id, Meshlet meshlet, float position_scale, uint vertices_address)
{
	ByteAddressBuffer geometry = ResourceDescriptorHeap[global_meshlets_geometry_buffer_id];
	uint3 position_bits = meshlet.getPositionBits();
	uint bit_offset = vertex_id * (position_bits.x + position_bits.y + position_bits.z);
	uint3 data = geometry.Load3(vertices_address + ((bit_offset >> 5) << 2));
	uint low = shiftRight64(data.y, data.x, bit_offset & 31);
	uint high = shiftRight64(data.z, data.y, bit_offset & 31);

	// Extract value by value and shift low and high to the next value
	uint3 offset;
	offset.x = lowBits(low, position_bits.x);

	low = shiftRight64(high, low, position_bits.x);
	high >>= position_bits.x;

	offset.y = lowBits(low, position_bits.y);

	low = shiftRight64(high, low, position_bits.y);

	offset.z = lowBits(low, position_bits.z);
	return meshlet.bound_min + float3(offset) * position_scale;
}

uint3 loadMeshletTriangle(uint triangle_id, uint triangles_address)
{
	ByteAddressBuffer geometry = ResourceDescriptorHeap[global_meshlets_geometry_buffer_id];
	uint address = triangles_address + triangle_id * 3;
	// every index is 1 byte (8 bits), three indices may happen in one uint or in two
	uint low = geometry.Load(address & ~3u); // '& ~3u' is fast way of '/ 4 * 4'
	uint high = geometry.Load((address + 2) & ~3u); // read where the last index is
	uint byte_shift = (address & 3) * 8;
	uint indices = shiftRight64(high, low, byte_shift);

	uint3 tri;
	tri.x = lowBits(indices, 8);
	tri.y = lowBits(indices >> 8, 8);
	tri.z = lowBits(indices >> 16, 8);
	return tri;
}

uint loadMeshletIndex(uint index_id, uint triangles_address)
{
	ByteAddressBuffer geometry = ResourceDescriptorHeap[global_meshlets_geometry_buffer_id];
	uint address = triangles_address + index_id;
	uint word = geometry.Load(address & ~3u);
	uint byte_shift = (address & 3) * 8;
	return lowBits(word >> byte_shift, 8);
}

struct RawVertexData
{
	float3 position;
	float3 normal;
	float4 tangent; // xyz = direction, w = bitangent sign
	float2 uv;
};

RawVertexData loadMeshletVertex(uint vertex_id, Meshlet meshlet, Mesh mesh, uint vertices_address)
{
	// Vertex layout: positions (bit sequence, up to 48 bits each) padded to 4 bytes, then attributes:
	// normal oct-snorm16 | [ tangent oct-snorm16 | sign int8 | pad 3B ] | [ uv float2 ]
	ByteAddressBuffer geometry = ResourceDescriptorHeap[global_meshlets_geometry_buffer_id];

	bool has_tangent = (mesh.attribute_flags & MESH_ATTR_TANGENT) != 0;
	bool has_uv = (mesh.attribute_flags & MESH_ATTR_UV) != 0;

	uint uv_offset = has_tangent ? 12u : 4u;
	uint attribute_stride = has_uv ? uv_offset + 8u : uv_offset;

	uint3 position_bits = meshlet.getPositionBits();
	uint vertex_bits = position_bits.x + position_bits.y + position_bits.z;
	uint positions_size = divideRoundUp(meshlet.getVertexCount() * vertex_bits, 32) * 4;
	uint attributes_offset = vertices_address + positions_size + vertex_id * attribute_stride;

	RawVertexData vertex;
	vertex.position = loadMeshletPosition(vertex_id, meshlet, mesh.position_scale, vertices_address);

	vertex.normal = octDecode(unpackSnorm16x2(geometry.Load(attributes_offset)));

	if (has_tangent)
	{
		uint2 packed_tangent = geometry.Load2(attributes_offset + 4);
		float3 tangent_dir = octDecode(unpackSnorm16x2(packed_tangent.x));
		float sign = (packed_tangent.y & 0xFF) == 1 ? 1.0 : -1.0;
		vertex.tangent = float4(tangent_dir, sign);
	} else
	{
		vertex.tangent = float4(0, 0, 0, 1);
	}

	vertex.uv = has_uv ? asfloat(geometry.Load2(attributes_offset + uv_offset)) : float2(0, 0);

	return vertex;
}
