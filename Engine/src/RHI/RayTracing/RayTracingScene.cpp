#include "pch.h"
#include "RayTracingScene.h"
#include "Rendering/GlobalBufferCache.h"
#include "Rendering/GeometryStreaming.h"
#include "Rendering/GlobalPipeline.h"

void RayTracingScene::setInstance(uint32_t slot, Engine::Mesh *mesh, const glm::mat4 &transform)
{
	InstanceEntry &entry = instances[slot];
	entry.mesh = mesh;
	entry.transform = transform;
}

void RayTracingScene::setInstanceFlags(uint32_t slot, RayTracingInstanceFlags instance_flags)
{
	instances[slot].instance_flags = instance_flags;
}

void RayTracingScene::setInstanceMask(uint32_t slot, uint8_t instance_mask)
{
	instances[slot].instance_mask = instance_mask;
}

void RayTracingScene::removeInstance(uint32_t slot)
{
	instances.erase(slot);
}

void RayTracingScene::invalidateMesh(Engine::Mesh *mesh)
{
	blases.erase(mesh);
	pending_meshlet_meshes.erase(mesh);
}

RHIBottomLevelAccelerationStructureRef RayTracingScene::ensure_blas(Engine::Mesh *mesh)
{
	auto it = blases.find(mesh);
	if (it != blases.end())
		return it->second;

	if (mesh->useMeshlets())
	{
		pending_meshlet_meshes.insert(mesh);
		return nullptr;
	}

	eastl::vector<RayTracingGeometry> geometries;
	RayTracingGeometry &geometry = geometries.emplace_back();
	geometry.vertex_buffer = mesh->indexed->vertex_buffer;
	geometry.vertex_buffer_offset = 0;
	geometry.vertex_buffer_stride = sizeof(Engine::Vertex);
	geometry.vertex_count = mesh->indexed->vertices.size();
	geometry.vertex_format = Format::R32G32B32_SFLOAT;

	geometry.index_buffer = GlobalBufferCache::getGlobalIndexBuffer();
	geometry.index_buffer_offset = mesh->indexed->first_index * sizeof(uint32_t);
	geometry.index_count = mesh->indexed->indices.size();
	geometry.index_format = IndexFormat::UINT32;

	auto blas = gDynamicRHI->createBottomLevelAccelerationStructure();
	blas->build(gDynamicRHI->getUploadCmdList(), geometries);
	blases[mesh] = blas;
	return blas;
}

void RayTracingScene::addMeshletBlasPasses(FrameGraph &frame_graph)
{
	if (pending_meshlet_meshes.empty())
		return;

	// Maybe in future better way is to just save small non meshleted fallback that is limited by triangle count. Its better than very coarse root meshlet
	struct MeshletDecodeJob
	{
		uint32_t meshlet_address;
		uint32_t page_address;
		float position_scale;
		uint32_t first_vertex;
		uint32_t first_triangle;
	};
	eastl::vector<MeshletDecodeJob> jobs;

	struct MeshletBlas
	{
		RHIBottomLevelAccelerationStructureRef blas;
		eastl::vector<RayTracingGeometry> geometries;
	};
	eastl::vector<MeshletBlas> meshlet_blases;

	uint32_t vertex_count = 0;
	uint32_t triangle_count = 0;
	for (Engine::Mesh *mesh : pending_meshlet_meshes)
	{
		const Engine::MeshletGeometry &meshlet_data = *mesh->meshlet_data;
		const LODGroup &root_group = meshlet_data.meshlet_lod_groups[meshlet_data.meshlet_lod_levels.back().group_offset];

		MeshletBlas &meshlet_blas = meshlet_blases.emplace_back();
		meshlet_blas.blas = gDynamicRHI->createBottomLevelAccelerationStructure();
		blases[mesh] = meshlet_blas.blas;

		uint32_t page_address = geometry_streaming.getRootPageOffset(mesh);
		const uint8_t *meshlets = geometry_streaming.getRootPageFileData(mesh);
		for (int i = 0; i < root_group.meshlet_count; i++)
		{
			Meshlet meshlet;
			memcpy(&meshlet, meshlets + i * sizeof(Meshlet), sizeof(Meshlet));

			MeshletDecodeJob &job = jobs.emplace_back();
			job.meshlet_address = page_address + i * sizeof(Meshlet);
			job.page_address = page_address;
			job.position_scale = mesh->position_scale;
			job.first_vertex = vertex_count;
			job.first_triangle = triangle_count;

			RayTracingGeometry &geometry = meshlet_blas.geometries.emplace_back();
			geometry.vertex_buffer_offset = vertex_count * sizeof(glm::highp_vec3);
			geometry.vertex_buffer_stride = sizeof(glm::highp_vec3);
			geometry.vertex_count = meshlet.vertex_count;
			geometry.vertex_format = Format::R32G32B32_SFLOAT;
			geometry.index_buffer_offset = triangle_count * sizeof(glm::highp_uvec3);
			geometry.index_count = meshlet.triangle_count * 3;
			geometry.index_format = IndexFormat::UINT32;

			vertex_count += meshlet.vertex_count;
			triangle_count += meshlet.triangle_count;
		}
	}
	pending_meshlet_meshes.clear();

	// Decode into shared Vertices/Indices buffers
	BufferDescription jobs_description;
	jobs_description.size = jobs.size() * sizeof(MeshletDecodeJob);
	jobs_description.usage_flags = BufferUsage::SHADER_RESOURCE;
	jobs_description.stride = sizeof(MeshletDecodeJob);
	RHIBufferRef jobs_buffer = gDynamicRHI->createBuffer(jobs_description, jobs.data());
	uint32_t job_count = jobs.size();

	frame_graph.addCallbackPass("Meshlet BLAS Decode",
	[=](RenderPassBuilder &builder)
	{
		builder.createBuffer(GFXRID(MeshletBlasVertices), sizeof(glm::highp_vec3), vertex_count, BufferUsage::UNORDERED_ACCESS | BufferUsage::ACCELERATION_STRUCTURE_BUILD_INPUT);
		builder.createBuffer(GFXRID(MeshletBlasIndices), sizeof(glm::highp_uvec3), triangle_count, BufferUsage::UNORDERED_ACCESS | BufferUsage::ACCELERATION_STRUCTURE_BUILD_INPUT);
		builder.writeBuffer(GFXRID(MeshletBlasVertices));
		builder.writeBuffer(GFXRID(MeshletBlasIndices));
	},
	[=](const RenderPassResources &resources, RHICommandList *cmd_list)
	{
		struct
		{
			uint32_t jobs_buffer_id;
			uint32_t vertices_buffer_id;
			uint32_t indices_buffer_id;
			uint32_t job_count;
		} constants;
		constants.job_count = job_count;
		constants.jobs_buffer_id = jobs_buffer->getShaderResourceView()->getBindlessIndex();
		constants.vertices_buffer_id = resources.getReadWriteBuffer(GFXRID(MeshletBlasVertices));
		constants.indices_buffer_id = resources.getReadWriteBuffer(GFXRID(MeshletBlasIndices));

		gGlobalPipeline->setupComputePipeline(gDynamicRHI->createShader(L"shaders/gpu_driven/meshlet_blas_decode.hlsl", ShaderType::COMPUTE));
		gGlobalPipeline->flushAndBind(cmd_list);
		gDynamicRHI->setConstantBufferData(0, &constants, sizeof(constants));
		cmd_list->dispatch(Math::divideRoundUp(job_count, 64), 1, 1);
	});

	// Build BLASes
	frame_graph.addCallbackPass("Meshlet BLAS Build",
	[](RenderPassBuilder &builder)
	{
		builder.readBuffer(GFXRID(MeshletBlasVertices));
		builder.readBuffer(GFXRID(MeshletBlasIndices));
		builder.setSideEffect(true);
	},
	[=](const RenderPassResources &resources, RHICommandList *cmd_list) mutable
	{
		for (MeshletBlas &meshlet_blas : meshlet_blases)
		{
			for (RayTracingGeometry &geometry : meshlet_blas.geometries)
			{
				geometry.vertex_buffer = resources.getBuffer(GFXRID(MeshletBlasVertices));
				geometry.index_buffer = resources.getBuffer(GFXRID(MeshletBlasIndices));
			}
			meshlet_blas.blas->build(cmd_list, meshlet_blas.geometries);
		}
	});
}

void RayTracingScene::update()
{
	eastl::vector<RayTracingInstance> rt_instances;
	rt_instances.reserve(instances.size());
	for (auto &[slot, entry] : instances)
	{
		if (!entry.mesh || entry.instance_mask == 0)
			continue;

		RHIBottomLevelAccelerationStructureRef blas = ensure_blas(entry.mesh);
		if (!blas)
			continue;

		RayTracingInstance &instance = rt_instances.emplace_back();
		instance.blas = blas;
		instance.transform = entry.transform;
		instance.instance_id = slot;
		instance.instance_mask = entry.instance_mask;
		instance.instance_contribution_to_hit_group_index = 0;
		instance.instance_flags = entry.instance_flags;
		if (!GFXOPTIONS(ray_traced_alpha_test))
			instance.instance_flags |= RayTracingInstanceFlags::FORCE_OPAQUE;
	}

	topLevelAS->build(rt_instances);
}
