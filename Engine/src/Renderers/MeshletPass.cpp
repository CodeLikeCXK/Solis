#include "pch.h"
#include "MeshletPass.h"
#include "Rendering/Renderer.h"
#include "Rendering/GlobalBufferCache.h"
#include "Rendering/GlobalPipeline.h"
#include "FrameGraph/FrameGraphData.h"
#include "FrameGraph/FrameGraphUtils.h"
#include "Core/Variables.h"
#include <algorithm>

namespace
{
#if defined(_M_ARM64)
constexpr uint32_t MAX_MESHLETS_PER_FRAME = 1 << 19;
constexpr uint32_t MAX_TRAVERSAL_TASKS = 1 << 18;
#else
constexpr uint32_t MAX_MESHLETS_PER_FRAME = 1 << 23;
constexpr uint32_t MAX_TRAVERSAL_TASKS = 1 << 22;
#endif
constexpr uint32_t INSTANCE_CULLING_THREADGROUP_SIZE = 64;
constexpr uint32_t MESHLET_CULLING_THREADGROUP_SIZE = 64;
constexpr uint32_t MESHLET_FIX_THREADGROUP_SIZE = 64;
constexpr uint32_t MAX_TRAVERSAL_LEVELS = 14;
constexpr uint32_t MAX_MESHLET_VERTICES_PER_INSTANCE = 128 * 3;

struct TraversalItem
{
	uint32_t instance_id;
	uint32_t packed;
};

struct MeshletCandidate
{
	uint32_t instance_id;
	uint32_t meshlet_address;
};
}

void MeshletPass::addMainCullingPasses(FrameGraph &fg, const MeshletCullDesc &desc)
{
	add_counter_init_pass(fg, desc, false);
	add_instance_culling_pass(fg, desc, false);
	add_traversal_pass(fg, desc, false);
	if (render_meshlets_mesh_shaders)
		add_dispatch_args_pass(fg, "Build Geometry Dispatch Args", GFXRID_ID(DispatchMeshIndirectArgs, desc.view_id), GFXRID_ID(VisibleMeshletsCount, desc.view_id), 1, MAX_MESHLETS_PER_FRAME);
	else
		add_draw_args_pass(fg, "Build Geometry Draw Args", GFXRID_ID(MeshletDrawArgs, desc.view_id), GFXRID_ID(VisibleMeshletsCount, desc.view_id), MAX_MESHLET_VERTICES_PER_INSTANCE, MAX_MESHLETS_PER_FRAME);
}

void MeshletPass::addFixCullingPasses(FrameGraph &fg, const MeshletCullDesc &desc)
{
	add_counter_init_pass(fg, desc, true);

	// Instance fix
	add_dispatch_args_pass(fg, "Build Instance Fix Dispatch Args", GFXRID_ID(InstanceFixDispatchArgs, desc.view_id), GFXRID_ID(OccludedInstancesCount, desc.view_id), INSTANCE_CULLING_THREADGROUP_SIZE, std::max(1u, desc.instance_count));
	add_instance_culling_pass(fg, desc, true);
	add_traversal_pass(fg, desc, true);

	// Meshlet fix
	add_dispatch_args_pass(fg, "Build Meshlet Fix Dispatch Args", GFXRID_ID(MeshletFixDispatchArgs, desc.view_id), GFXRID_ID(OccludedMeshletsCount, desc.view_id), MESHLET_FIX_THREADGROUP_SIZE, MAX_MESHLETS_PER_FRAME);
	add_meshlet_fix_pass(fg, desc);

	if (render_meshlets_mesh_shaders)
		add_dispatch_args_pass(fg, "Build Geometry Dispatch Args", GFXRID_ID(DispatchMeshIndirectArgs, desc.view_id), GFXRID_ID(VisibleMeshletsCount, desc.view_id), 1, MAX_MESHLETS_PER_FRAME);
	else
		add_draw_args_pass(fg, "Build Geometry Draw Args", GFXRID_ID(MeshletDrawArgs, desc.view_id), GFXRID_ID(VisibleMeshletsCount, desc.view_id), MAX_MESHLET_VERTICES_PER_INSTANCE, MAX_MESHLETS_PER_FRAME);
}

void MeshletPass::add_counter_init_pass(FrameGraph &fg, const MeshletCullDesc &desc, bool is_fix)
{
	uint32_t view_id = desc.view_id;
	uint32_t safe_instance_count = std::max(1u, desc.instance_count);
	fg.addCallbackPass("Init Counters",
	[&, is_fix, view_id, safe_instance_count](RenderPassBuilder &builder)
	{
		if (!is_fix)
		{
			builder.createBuffer(GFXRID_ID(TraversalQueueA, view_id), sizeof(TraversalItem), MAX_TRAVERSAL_TASKS, BufferUsage::UNORDERED_ACCESS);
			builder.createBuffer(GFXRID_ID(TraversalQueueB, view_id), sizeof(TraversalItem), MAX_TRAVERSAL_TASKS, BufferUsage::UNORDERED_ACCESS);
			builder.createBuffer(GFXRID_ID(TraversalCountA, view_id), sizeof(uint32_t), 1, BufferUsage::UNORDERED_ACCESS);
			builder.createBuffer(GFXRID_ID(TraversalCountB, view_id), sizeof(uint32_t), 1, BufferUsage::UNORDERED_ACCESS);
			builder.createBuffer(GFXRID_ID(TraversalDispatchArgs, view_id), sizeof(DispatchIndirect), 1, BufferUsage::INDIRECT_ARGS | BufferUsage::UNORDERED_ACCESS);
			builder.createBuffer(GFXRID_ID(VisibleMeshlets, view_id), sizeof(MeshletCandidate), MAX_MESHLETS_PER_FRAME, BufferUsage::UNORDERED_ACCESS);
			builder.createBuffer(GFXRID_ID(VisibleMeshletsCount, view_id), sizeof(uint32_t), 1, BufferUsage::INDIRECT_ARGS | BufferUsage::UNORDERED_ACCESS);
			builder.createBuffer(GFXRID_ID(OccludedMeshlets, view_id), sizeof(MeshletCandidate), MAX_MESHLETS_PER_FRAME, BufferUsage::UNORDERED_ACCESS);
			builder.createBuffer(GFXRID_ID(OccludedMeshletsCount, view_id), sizeof(uint32_t), 1, BufferUsage::UNORDERED_ACCESS);
			builder.createBuffer(GFXRID_ID(OccludedInstances, view_id), sizeof(uint32_t), safe_instance_count, BufferUsage::UNORDERED_ACCESS);
			builder.createBuffer(GFXRID_ID(OccludedInstancesCount, view_id), sizeof(uint32_t), 1, BufferUsage::UNORDERED_ACCESS);
			if (!render_meshlets_mesh_shaders)
				builder.createBuffer(GFXRID_ID(MeshletDrawArgs, view_id), sizeof(DrawIndirect), 1, BufferUsage::INDIRECT_ARGS | BufferUsage::UNORDERED_ACCESS);
		}

		builder.writeBuffer(GFXRID_ID(TraversalCountA, view_id));
		builder.writeBuffer(GFXRID_ID(TraversalCountB, view_id));
		builder.writeBuffer(GFXRID_ID(VisibleMeshletsCount, view_id));
		builder.writeBuffer(GFXRID_ID(OccludedMeshletsCount, view_id));
		builder.writeBuffer(GFXRID_ID(OccludedInstancesCount, view_id));
	},
	[=](const RenderPassResources &resources, RHICommandList *cmd_list)
	{
		struct
		{
			uint32_t traversal_count_a_buffer_id;
			uint32_t traversal_count_b_buffer_id;
			uint32_t visible_meshlets_count_buffer_id;
			uint32_t occluded_meshlets_count_buffer_id;
			uint32_t occluded_instances_count_buffer_id;
			uint32_t reset_occluded;
		} constants;
		constants.traversal_count_a_buffer_id = resources.getReadWriteBuffer(GFXRID_ID(TraversalCountA, view_id));
		constants.traversal_count_b_buffer_id = resources.getReadWriteBuffer(GFXRID_ID(TraversalCountB, view_id));
		constants.visible_meshlets_count_buffer_id = resources.getReadWriteBuffer(GFXRID_ID(VisibleMeshletsCount, view_id));
		constants.occluded_meshlets_count_buffer_id = resources.getReadWriteBuffer(GFXRID_ID(OccludedMeshletsCount, view_id));
		constants.occluded_instances_count_buffer_id = resources.getReadWriteBuffer(GFXRID_ID(OccludedInstancesCount, view_id));
		constants.reset_occluded = is_fix ? 0u : 1u;

		gGlobalPipeline->setupComputePipeline(gDynamicRHI->createShader(L"shaders/gpu_driven/meshlet_init_counters.hlsl", ShaderType::COMPUTE));
		gGlobalPipeline->flushAndBind(cmd_list);
		gDynamicRHI->setConstantBufferData(0, &constants, sizeof(constants));
		cmd_list->dispatch(1, 1, 1);
	});
}

void MeshletPass::add_instance_culling_pass(FrameGraph &fg, const MeshletCullDesc &desc, bool is_fix)
{
	uint32_t view_id = desc.view_id;
	fg.addCallbackPass("Cull Instances",
	[&, is_fix, view_id](RenderPassBuilder &builder)
	{
		builder.writeBuffer(GFXRID_ID(TraversalQueueA, view_id));
		builder.writeBuffer(GFXRID_ID(TraversalCountA, view_id));
		builder.writeBuffer(GFXRID_ID(OccludedInstances, view_id));
		builder.writeBuffer(GFXRID_ID(OccludedInstancesCount, view_id));
		builder.readBuffer(GFXRID(InstancesPassMask));
		builder.readBuffer(GFXRID(CullViews));
		if (desc.use_occlusion)
		{
			builder.createPersistentTexture(desc.hiz, desc.hiz_description);
			builder.readTexture(desc.hiz);
		}
		if (is_fix)
			builder.readIndirectArgsBuffer(GFXRID_ID(InstanceFixDispatchArgs, view_id));
	},
	[=](const RenderPassResources &resources, RHICommandList *cmd_list)
	{
		gGlobalPipeline->setupComputePipeline(gDynamicRHI->createShader(L"shaders/gpu_driven/meshlet_cull_instances.hlsl", ShaderType::COMPUTE, "CSMain",
											  {
												  {"IS_FIX", is_fix ? "1" : "0"},
												  {"REVERSE_Z", desc.reverse_z ? "1" : "0"},
												  {"USE_OCCLUSION", desc.use_occlusion ? "1" : "0"},
												  {"HIZ_OCCLUSION_DEBUG", render_culling_hiz_debug ? "1" : "0"},
												  {"THREADGROUP_SIZE", std::to_string(INSTANCE_CULLING_THREADGROUP_SIZE).c_str()}
											  }));
		gGlobalPipeline->flushAndBind(cmd_list);

		struct
		{
			uint32_t view_id;
			uint32_t cull_views_buffer_id;
			uint32_t traversal_queue_a_buffer_id;
			uint32_t traversal_count_a_buffer_id;
			uint32_t max_queue_size;
			uint32_t occluded_instances_buffer_id;
			uint32_t occluded_instances_count_buffer_id;
			uint32_t instances_pass_mask_buffer_id;
			uint32_t instances_count;
			uint32_t hiz_tex_id;
			uint32_t hiz_width;
			uint32_t hiz_height;
			uint32_t hiz_mips;
			uint32_t current_pass_mask;
		} constants = {};
		constants.view_id = view_id;
		constants.cull_views_buffer_id = resources.getReadBuffer(GFXRID(CullViews));
		constants.traversal_queue_a_buffer_id = resources.getReadWriteBuffer(GFXRID_ID(TraversalQueueA, view_id));
		constants.traversal_count_a_buffer_id = resources.getReadWriteBuffer(GFXRID_ID(TraversalCountA, view_id));
		constants.max_queue_size = MAX_TRAVERSAL_TASKS;
		constants.occluded_instances_buffer_id = resources.getReadWriteBuffer(GFXRID_ID(OccludedInstances, view_id));
		constants.occluded_instances_count_buffer_id = resources.getReadWriteBuffer(GFXRID_ID(OccludedInstancesCount, view_id));
		constants.instances_pass_mask_buffer_id = resources.getReadBuffer(GFXRID(InstancesPassMask));
		constants.instances_count = desc.instance_count;
		constants.current_pass_mask = desc.pass_mask;

		if (desc.use_occlusion)
		{
			RHITexture *hiz = resources.getTexture(desc.hiz);
			constants.hiz_tex_id = hiz->getShaderResourceView(ALL_MIPS, desc.hiz_layer)->getBindlessIndex();
			constants.hiz_width = hiz->getWidth();
			constants.hiz_height = hiz->getHeight();
			constants.hiz_mips = hiz->getMipLevels();
		}

		gDynamicRHI->setConstantBufferData(0, &constants, sizeof(constants));

		if (is_fix)
		{
			cmd_list->dispatchIndirect(resources.getBuffer(GFXRID_ID(InstanceFixDispatchArgs, view_id)), 1);
		} else
		{
			cmd_list->dispatch(Math::divideRoundUp(desc.instance_count, INSTANCE_CULLING_THREADGROUP_SIZE), 1, 1);
		}
	});
}

void MeshletPass::add_traversal_pass(FrameGraph &fg, const MeshletCullDesc &desc, bool is_fix)
{
	uint32_t view_id = desc.view_id;
	for (uint32_t level = 0; level < MAX_TRAVERSAL_LEVELS; level++)
	{
		bool ping = (level % 2) == 0;
		GraphicsResourceName in_queue = ping ? GFXRID_ID(TraversalQueueA, view_id) : GFXRID_ID(TraversalQueueB, view_id);
		GraphicsResourceName in_count = ping ? GFXRID_ID(TraversalCountA, view_id) : GFXRID_ID(TraversalCountB, view_id);
		GraphicsResourceName out_queue = ping ? GFXRID_ID(TraversalQueueB, view_id) : GFXRID_ID(TraversalQueueA, view_id);
		GraphicsResourceName out_count = ping ? GFXRID_ID(TraversalCountB, view_id) : GFXRID_ID(TraversalCountA, view_id);

		add_dispatch_args_pass(fg, "Build Traversal Dispatch Args", GFXRID_ID(TraversalDispatchArgs, view_id), in_count, 1, MAX_TRAVERSAL_TASKS, out_count);

		fg.addCallbackPass("Traversal Level",
		[&, is_fix, view_id, in_queue, in_count, out_queue, out_count](RenderPassBuilder &builder)
		{
			builder.readIndirectArgsBuffer(GFXRID_ID(TraversalDispatchArgs, view_id));
			builder.readBuffer(in_queue);
			builder.readBuffer(in_count);
			builder.writeBuffer(out_queue);
			builder.writeBuffer(out_count);
			builder.writeBuffer(GFXRID_ID(VisibleMeshlets, view_id));
			builder.writeBuffer(GFXRID_ID(VisibleMeshletsCount, view_id));
			builder.writeBuffer(GFXRID_ID(OccludedMeshlets, view_id));
			builder.writeBuffer(GFXRID_ID(OccludedMeshletsCount, view_id));
			builder.readBuffer(GFXRID(PageTableBuffer));
			builder.writeBuffer(GFXRID(StreamRequestsBuffer));
			builder.writeBuffer(GFXRID(PageFramesBuffer));
			builder.readBuffer(GFXRID(CullViews));

			if (desc.use_occlusion)
				builder.readTexture(desc.hiz);
		},
		[=](const RenderPassResources &resources, RHICommandList *cmd_list)
		{
			gGlobalPipeline->setupComputePipeline(gDynamicRHI->createShader(L"shaders/gpu_driven/meshlet_traverse.hlsl", ShaderType::COMPUTE, "CSMain",
												  {
													  {"IS_FIX", is_fix ? "1" : "0"},
													  {"REVERSE_Z", desc.reverse_z ? "1" : "0"},
													  {"USE_OCCLUSION", desc.use_occlusion ? "1" : "0"},
													  {"THREADGROUP_SIZE", std::to_string(MESHLET_CULLING_THREADGROUP_SIZE).c_str()}
												  }));
			gGlobalPipeline->flushAndBind(cmd_list);

			struct
			{
				uint32_t view_id;
				uint32_t cull_views_buffer_id;
				uint32_t queue_in_buffer_id;
				uint32_t count_in_buffer_id;
				uint32_t queue_out_buffer_id;
				uint32_t count_out_buffer_id;
				uint32_t visible_meshlets_buffer_id;
				uint32_t visible_meshlets_count_buffer_id;
				uint32_t occluded_meshlets_buffer_id;
				uint32_t occluded_meshlets_count_buffer_id;
				uint32_t max_queue_size;
				uint32_t max_meshlets;
				uint32_t hiz_tex_id;
				uint32_t hiz_width;
				uint32_t hiz_height;
				uint32_t hiz_mips;
				uint32_t page_table_buffer_id;
				uint32_t stream_requests_buffer_id;
				uint32_t page_frames_buffer_id;
			} constants = {};
			constants.view_id = view_id;
			constants.cull_views_buffer_id = resources.getReadBuffer(GFXRID(CullViews));
			constants.queue_in_buffer_id = resources.getReadBuffer(in_queue);
			constants.count_in_buffer_id = resources.getReadBuffer(in_count);
			constants.queue_out_buffer_id = resources.getReadWriteBuffer(out_queue);
			constants.count_out_buffer_id = resources.getReadWriteBuffer(out_count);
			constants.visible_meshlets_buffer_id = resources.getReadWriteBuffer(GFXRID_ID(VisibleMeshlets, view_id));
			constants.visible_meshlets_count_buffer_id = resources.getReadWriteBuffer(GFXRID_ID(VisibleMeshletsCount, view_id));
			constants.occluded_meshlets_buffer_id = resources.getReadWriteBuffer(GFXRID_ID(OccludedMeshlets, view_id));
			constants.occluded_meshlets_count_buffer_id = resources.getReadWriteBuffer(GFXRID_ID(OccludedMeshletsCount, view_id));
			constants.max_queue_size = MAX_TRAVERSAL_TASKS;
			constants.max_meshlets = MAX_MESHLETS_PER_FRAME;

			if (desc.use_occlusion)
			{
				RHITexture *hiz = resources.getTexture(desc.hiz);
				constants.hiz_tex_id = hiz->getShaderResourceView(ALL_MIPS, desc.hiz_layer)->getBindlessIndex();
				constants.hiz_width = hiz->getWidth();
				constants.hiz_height = hiz->getHeight();
				constants.hiz_mips = hiz->getMipLevels();
			}

			constants.page_table_buffer_id = resources.getReadBuffer(GFXRID(PageTableBuffer));
			constants.stream_requests_buffer_id = resources.getReadWriteBuffer(GFXRID(StreamRequestsBuffer));
			constants.page_frames_buffer_id = resources.getReadWriteBuffer(GFXRID(PageFramesBuffer));
			gDynamicRHI->setConstantBufferData(0, &constants, sizeof(constants));
			cmd_list->dispatchIndirect(resources.getBuffer(GFXRID_ID(TraversalDispatchArgs, view_id)), 1);
		});
	}
}

void MeshletPass::add_meshlet_fix_pass(FrameGraph &fg, const MeshletCullDesc &desc)
{
	uint32_t view_id = desc.view_id;
	fg.addCallbackPass("Cull Meshlets Fix",
	[&, view_id](RenderPassBuilder &builder)
	{
		builder.writeBuffer(GFXRID_ID(VisibleMeshlets, view_id));
		builder.writeBuffer(GFXRID_ID(VisibleMeshletsCount, view_id));
		builder.writeBuffer(GFXRID_ID(OccludedMeshlets, view_id));
		builder.writeBuffer(GFXRID_ID(OccludedMeshletsCount, view_id));
		builder.readIndirectArgsBuffer(GFXRID_ID(MeshletFixDispatchArgs, view_id));
		builder.readBuffer(GFXRID(CullViews));
		builder.readTexture(desc.hiz);
	},
	[=](const RenderPassResources &resources, RHICommandList *cmd_list)
	{
		gGlobalPipeline->setupComputePipeline(gDynamicRHI->createShader(L"shaders/gpu_driven/meshlet_cull_fix.hlsl", ShaderType::COMPUTE, "CSMain",
											  {
												  {"REVERSE_Z", desc.reverse_z ? "1" : "0"},
												  {"USE_OCCLUSION", desc.use_occlusion ? "1" : "0"},
												  {"THREADGROUP_SIZE", std::to_string(MESHLET_FIX_THREADGROUP_SIZE).c_str()}
											  }));
		gGlobalPipeline->flushAndBind(cmd_list);

		struct
		{
			uint32_t view_id;
			uint32_t cull_views_buffer_id;
			uint32_t visible_meshlets_buffer_id;
			uint32_t visible_meshlets_count_buffer_id;
			uint32_t max_meshlets;
			uint32_t occluded_meshlets_buffer_id;
			uint32_t occluded_meshlets_count_buffer_id;
			uint32_t hiz_tex_id;
			uint32_t hiz_width;
			uint32_t hiz_height;
			uint32_t hiz_mips;
		} constants = {};
		constants.view_id = view_id;
		constants.cull_views_buffer_id = resources.getReadBuffer(GFXRID(CullViews));
		constants.visible_meshlets_buffer_id = resources.getReadWriteBuffer(GFXRID_ID(VisibleMeshlets, view_id));
		constants.visible_meshlets_count_buffer_id = resources.getReadWriteBuffer(GFXRID_ID(VisibleMeshletsCount, view_id));
		constants.max_meshlets = MAX_MESHLETS_PER_FRAME;
		constants.occluded_meshlets_buffer_id = resources.getReadWriteBuffer(GFXRID_ID(OccludedMeshlets, view_id));
		constants.occluded_meshlets_count_buffer_id = resources.getReadWriteBuffer(GFXRID_ID(OccludedMeshletsCount, view_id));

		RHITexture *hiz = resources.getTexture(desc.hiz);
		constants.hiz_tex_id = hiz->getShaderResourceView(ALL_MIPS, desc.hiz_layer)->getBindlessIndex();
		constants.hiz_width = hiz->getWidth();
		constants.hiz_height = hiz->getHeight();
		constants.hiz_mips = hiz->getMipLevels();

		gDynamicRHI->setConstantBufferData(0, &constants, sizeof(constants));

		cmd_list->dispatchIndirect(resources.getBuffer(GFXRID_ID(MeshletFixDispatchArgs, view_id)), 1);
	});
}

void MeshletPass::add_dispatch_args_pass(FrameGraph &fg, const char *name, GraphicsResourceName args_id, GraphicsResourceName count_id, uint32_t group_size, uint32_t max_count, std::optional<GraphicsResourceName> reset_count_id)
{
	fg.addCallbackPass(name,
	[&](RenderPassBuilder &builder)
	{
		if (!builder.isBufferCreated(args_id))
			builder.createBuffer(args_id, sizeof(DispatchIndirect), 1, BufferUsage::INDIRECT_ARGS | BufferUsage::UNORDERED_ACCESS);
		builder.writeBuffer(args_id);
		builder.readBuffer(count_id);
		if (reset_count_id.has_value())
			builder.writeBuffer(*reset_count_id);
	},
	[=](const RenderPassResources &resources, RHICommandList *cmd_list)
	{
		struct
		{
			uint32_t count_buffer_id;
			uint32_t indirect_args_buffer_id;
			uint32_t group_size;
			uint32_t max_count;
			uint32_t reset_count_buffer_id;
			uint32_t has_reset_count;
			uint32_t vertex_count_per_instance;
		} constants = {};
		constants.count_buffer_id = resources.getReadBuffer(count_id);
		constants.indirect_args_buffer_id = resources.getReadWriteBuffer(args_id);
		constants.group_size = group_size;
		constants.max_count = max_count;
		constants.reset_count_buffer_id = reset_count_id.has_value() ? resources.getReadWriteBuffer(*reset_count_id) : 0;
		constants.has_reset_count = reset_count_id.has_value() ? 1u : 0u;

		gGlobalPipeline->setupComputePipeline(gDynamicRHI->createShader(L"shaders/gpu_driven/build_indirect_args.hlsl", ShaderType::COMPUTE, "CSMain"));
		gGlobalPipeline->flushAndBind(cmd_list);
		gDynamicRHI->setConstantBufferData(0, &constants, sizeof(constants));
		cmd_list->dispatch(1, 1, 1);
	});
}

void MeshletPass::add_draw_args_pass(FrameGraph &fg, const char *name, GraphicsResourceName args_id, GraphicsResourceName count_id, uint32_t vertex_count_per_instance, uint32_t max_count)
{
	fg.addCallbackPass(name,
	[&](RenderPassBuilder &builder)
	{
		if (!builder.isBufferCreated(args_id))
			builder.createBuffer(args_id, sizeof(DrawIndirect), 1, BufferUsage::INDIRECT_ARGS | BufferUsage::UNORDERED_ACCESS);
		builder.writeBuffer(args_id);
		builder.readBuffer(count_id);
	},
	[=](const RenderPassResources &resources, RHICommandList *cmd_list)
	{
		struct
		{
			uint32_t count_buffer_id;
			uint32_t indirect_args_buffer_id;
			uint32_t group_size;
			uint32_t max_count;
			uint32_t reset_count_buffer_id;
			uint32_t has_reset_count;
			uint32_t vertex_count_per_instance;
		} constants = {};
		constants.count_buffer_id = resources.getReadBuffer(count_id);
		constants.indirect_args_buffer_id = resources.getReadWriteBuffer(args_id);
		constants.group_size = 1;
		constants.max_count = max_count;
		constants.vertex_count_per_instance = vertex_count_per_instance;

		gGlobalPipeline->setupComputePipeline(gDynamicRHI->createShader(L"shaders/gpu_driven/build_indirect_args.hlsl", ShaderType::COMPUTE, "CSBuildDrawArgs"));
		gGlobalPipeline->flushAndBind(cmd_list);
		gDynamicRHI->setConstantBufferData(0, &constants, sizeof(constants));
		cmd_list->dispatch(1, 1, 1);
	});
}
