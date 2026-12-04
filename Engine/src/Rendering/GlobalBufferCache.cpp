#include "pch.h"
#include "GlobalBufferCache.h"
#include "Core/Variables.h"
#include "RHI/DynamicRHI.h"

void GlobalBufferCache::GlobalBuffer::init(uint64_t initial_max_size, BufferUsage usage_flags, const char *name, bool growable)
{
	this->initial_max_size = initial_max_size;
	buffer_usage_flags = usage_flags;
	read_state = hasAnyFlags(usage_flags, BufferUsage::INDEX) ? ResourceState::SHADER_RESOURCE | ResourceState::INDEX_BUFFER : ResourceState::SHADER_RESOURCE;
	debug_name = name;
	can_grow = growable;

	if (!can_grow && initial_max_size > 0)
		ensure_created(initial_max_size);
}

void GlobalBufferCache::GlobalBuffer::ensure_created(uint64_t minimum_size)
{
	if (buffer)
		return;

	uint64_t new_size = eastl::max(minimum_size, initial_max_size);

	BufferDescription desc;
	desc.size = new_size;
	desc.usage_flags = buffer_usage_flags;
	desc.stride = sizeof(uint32_t);
	buffer = gDynamicRHI->createBuffer(desc);
	buffer->setDebugName(debug_name);

	max_size = new_size;
	free_ranges.push_back({0, new_size});
}

uint64_t GlobalBufferCache::GlobalBuffer::allocate_range(uint64_t needed_size, RHICommandList *cmd_list)
{
	ensure_created(needed_size);

	auto find_first_fit = [&]()
	{
		for (auto it = free_ranges.begin(); it != free_ranges.end(); ++it)
		{
			if (it->size >= needed_size)
				return it;
		}
		return free_ranges.end();
	};

	auto fit = find_first_fit();

	if (fit == free_ranges.end())
	{
		if (!can_grow || !cmd_list)
			return UINT64_MAX;

		uint64_t new_size = eastl::max(max_size + needed_size, max_size * 3);
		CORE_INFO("[GlobalBufferCache] {} buffer grow: {} -> {} bytes\n", debug_name, max_size, new_size);

		BufferDescription desc;
		desc.size = new_size;
		desc.usage_flags = buffer_usage_flags;
		desc.stride = sizeof(uint32_t);
		RHIBufferRef new_buffer = gDynamicRHI->createBuffer(desc);
		new_buffer->setDebugName(debug_name);

		cmd_list->copyBuffer(buffer, new_buffer, 0, 0, max_size);

		buffer = new_buffer;
		remove(max_size, new_size - max_size);
		max_size = new_size;

		fit = find_first_fit();
		if (fit == free_ranges.end())
			return UINT64_MAX;
	}

	uint64_t offset = fit->offset;

	if (fit->size > needed_size)
	{
		fit->offset += needed_size;
		fit->size -= needed_size;
	} else
	{
		free_ranges.erase(fit);
	}

	return offset;
}

uint64_t GlobalBufferCache::GlobalBuffer::add(const void *cpu_data, uint64_t size, RHICommandList *cmd_list)
{
	uint64_t offset = allocate_range(size, cmd_list);
	if (offset == UINT64_MAX)
		return UINT64_MAX;

	BufferDescription staging_desc;
	staging_desc.size = size;
	staging_desc.memory = BufferMemory::UPLOAD;
	staging_desc.stride = sizeof(uint32_t);
	RHIBufferRef staging = gDynamicRHI->createBuffer(staging_desc, cpu_data);

	cmd_list->copyBuffer(staging, buffer, 0, offset, size);
	buffer->transitState(cmd_list, read_state);
	return offset;
}

void GlobalBufferCache::GlobalBuffer::write(uint64_t offset, RHIBuffer *src_buffer, uint64_t src_offset, uint64_t size, RHICommandList *cmd_list)
{
	cmd_list->copyBuffer(src_buffer, buffer, src_offset, offset, size);
	buffer->transitState(cmd_list, read_state);
}

void GlobalBufferCache::GlobalBuffer::remove(uint64_t offset, uint64_t size)
{
	FreeRange range = {offset, size};

	auto it = eastl::lower_bound(free_ranges.begin(), free_ranges.end(), range,
		[](const FreeRange &a, const FreeRange &b) { return a.offset < b.offset; });
	it = free_ranges.insert(it, range);

	auto next = it + 1;
	if (next != free_ranges.end() && it->offset + it->size == next->offset)
	{
		it->size += next->size;
		free_ranges.erase(next);
	}
	if (it != free_ranges.begin())
	{
		auto prev = it - 1;
		if (prev->offset + prev->size == it->offset)
		{
			prev->size += it->size;
			free_ranges.erase(it);
		}
	}
}

void GlobalBufferCache::shutdown()
{
	indices = GlobalBuffer{};
	geometry = GlobalBuffer{};
	lod_groups = GlobalBuffer{};
	lod_nodes = GlobalBuffer{};
	mesh_offsets.clear();
}

uint32_t GlobalBufferCache::addIndexData(const uint32_t *data, uint32_t count, RHICommandList *cmd_list)
{
	if (!indices.isInitialized())
	{
		BufferUsage usage_flags = BufferUsage::INDEX | BufferUsage::SHADER_RESOURCE;
		if (engine_ray_tracing)
			usage_flags |= BufferUsage::ACCELERATION_STRUCTURE_BUILD_INPUT;
		indices.init(64ull * 1024 * 1024, usage_flags, "Global Index Buffer");
	}
	return indices.add(data, count * sizeof(uint32_t), cmd_list) / sizeof(uint32_t);
}

void GlobalBufferCache::removeIndexData(uint32_t first_index, uint32_t count)
{
	indices.remove(first_index * sizeof(uint32_t), count * sizeof(uint32_t));
}

void GlobalBufferCache::registerMeshOffsets(size_t mesh_id, uint64_t lod_groups_offset, uint64_t lod_nodes_offset)
{
	mesh_offsets[mesh_id] = {lod_groups_offset, lod_nodes_offset};
}

GlobalBufferCache::MeshGlobalOffsets GlobalBufferCache::getMeshOffsets(size_t mesh_id)
{
	return mesh_offsets.at(mesh_id);
}

uint64_t GlobalBufferCache::addMeshletLodGroupData(LODGroup *data, uint32_t count, RHICommandList *cmd_list)
{
	if (!lod_groups.isInitialized())
	{
		const uint64_t max_elements = (gDynamicRHI && gDynamicRHI->getCaps().is_uma) ? 512'000ull : 3'000'000ull;
		lod_groups.init(max_elements * sizeof(LODGroup), BufferUsage::SHADER_RESOURCE, "LOD Groups");
	}
	uint64_t byte_offset = lod_groups.add(data, count * sizeof(LODGroup), cmd_list);
	return byte_offset == UINT64_MAX ? UINT64_MAX : byte_offset / sizeof(LODGroup);
}

uint64_t GlobalBufferCache::addLodNodeData(LodNode *data, uint32_t count, RHICommandList *cmd_list)
{
	if (!lod_nodes.isInitialized())
	{
		const uint64_t max_elements = (gDynamicRHI && gDynamicRHI->getCaps().is_uma) ? 512'000ull : 3'000'000ull;
		lod_nodes.init(max_elements * sizeof(LodNode), BufferUsage::SHADER_RESOURCE, "LOD Nodes");
	}
	uint64_t byte_offset = lod_nodes.add(data, count * sizeof(LodNode), cmd_list);
	return byte_offset == UINT64_MAX ? UINT64_MAX : byte_offset / sizeof(LodNode);
}

void GlobalBufferCache::init_geometry()
{
	if (!geometry.isInitialized())
	{
		uint64_t geom_budget = 1024ull * 1024 * 1024 * 3 / 2;
		if (gDynamicRHI && gDynamicRHI->getCaps().is_uma)
			geom_budget = 256ull * 1024 * 1024;
#if defined(_M_ARM64)
		geom_budget = std::min(geom_budget, 256ull * 1024 * 1024);
#endif
		geometry.init(geom_budget, BufferUsage::VERTEX | BufferUsage::INDEX | BufferUsage::SHADER_RESOURCE, "Global Meshlet Geometry", false);
	}
}

uint64_t GlobalBufferCache::addMeshletGeometryData(const void *data, uint32_t size, RHICommandList *cmd_list)
{
	init_geometry();
	return geometry.add(data, size, cmd_list);
}

void GlobalBufferCache::removeMeshletGeometryData(uint64_t offset, uint64_t size)
{
	geometry.remove(offset, size);
}

uint64_t GlobalBufferCache::allocateMeshletGeometryData(uint64_t size)
{
	init_geometry();
	return geometry.allocate(size);
}

void GlobalBufferCache::writeMeshletGeometryData(uint64_t offset, RHIBuffer *source, uint64_t source_offset, uint32_t size, RHICommandList *cmd_list)
{
	geometry.write(offset, source, source_offset, size, cmd_list);
}
