#include "pch.h"
#include "UpscaleRenderer.h"
#include "Core/Variables.h"
#include "Rendering/Renderer.h"
#include "RHI/Upscaler.h"
#include "RHI/BindlessResources.h"
#include "FrameGraph/FrameGraph.h"
#include "FrameGraph/FrameGraphData.h"
#include "FrameGraph/RenderPassBuilder.h"
#include "FrameGraph/RenderPassResources.h"
#include "Rendering/GlobalPipeline.h"
#include <algorithm>

glm::ivec2 UpscaleRenderer::getRenderResolution(glm::ivec2 output_resolution)
{
	Upscaler *upscaler = gDynamicRHI->getUpscaler();
	if (!Renderer::isUpscalerActive())
	{
		if (last_render_resolution != glm::ivec2(0))
		{
			gDynamicRHI->waitGPU();
			gDynamicRHI->getBindlessResources()->setSamplersMipBias(0.0f);
		}
		history_valid = false;
		last_render_resolution = glm::ivec2(0);

		float scale = std::clamp(render_scale.get(), 0.25f, 1.0f);
		return glm::ivec2(
			std::max(1, (int)std::round(output_resolution.x * scale)),
			std::max(1, (int)std::round(output_resolution.y * scale)));
	}

	glm::ivec2 render_resolution = upscaler->getRenderResolution(output_resolution);

	if (render_resolution != last_render_resolution)
	{
		gDynamicRHI->waitGPU();
		upscaler->freeResources();
		last_render_resolution = render_resolution;
		history_valid = false;

		float mip_bias = getMipBias((float)render_resolution.x / output_resolution.x);
		gDynamicRHI->getBindlessResources()->setSamplersMipBias(mip_bias);
	}

	return render_resolution;
}

void UpscaleRenderer::addPasses(FrameGraph &frame_graph)
{
	GraphicsResourceName color_input = GFXOPTIONS(ssr).enabled ? GFXRID(SSR) : GFXRID(FinalNoPostTexture);

	if (!Renderer::isUpscalerActive())
	{
		if (Renderer::getRenderWidth() == Renderer::getOutputWidth() && Renderer::getRenderHeight() == Renderer::getOutputHeight())
			return;

		frame_graph.addCallbackPass("Bilinear Upscale",
		[&](RenderPassBuilder &builder)
		{
			TextureDescription input_desc = builder.getTextureDescription(color_input);
			builder.createTexture(GFXRID(UpscaledColor), Renderer::getOutputWidth(), Renderer::getOutputHeight(), input_desc.format);

			builder.readTexture(color_input);
			builder.writeTexture(GFXRID(UpscaledColor));
		},
		[=](const RenderPassResources &resources, RHICommandList *cmd_list)
		{
			auto output_tex = resources.getTexture(GFXRID(UpscaledColor));
			cmd_list->setRenderTargets({output_tex}, nullptr, -1, 0, true);

			uint32_t src_tex_id = resources.getReadTexture(color_input);
			gGlobalPipeline->bindScreenQuadPipeline(cmd_list, gDynamicRHI->createShader(L"shaders/utility/blit.hlsl", ShaderType::FRAGMENT));
			gDynamicRHI->setConstantBufferData(0, &src_tex_id, sizeof(src_tex_id));
			cmd_list->drawInstanced(6, 1, 0, 0);

			cmd_list->resetRenderTargets();
		});
		return;
	}

	bool reset_history = !history_valid || gDynamicRHI->getFrame() != last_frame + 1;
	history_valid = true;
	last_frame = gDynamicRHI->getFrame();

	frame_graph.addCallbackPass("DLSS Upscale",
	[&](RenderPassBuilder &builder)
	{
		TextureDescription input_desc = builder.getTextureDescription(color_input);
		builder.createTexture(GFXRID(UpscaledColor), Renderer::getOutputWidth(), Renderer::getOutputHeight(), input_desc.format);

		builder.readTexture(color_input);
		builder.readTexture(GFXRID(GBufferDepth));
		builder.readTexture(GFXRID(MotionVectors));
		builder.writeUAVTexture(GFXRID(UpscaledColor));
	},
	[=](const RenderPassResources &resources, RHICommandList *cmd_list)
	{
		Upscaler *upscaler = gDynamicRHI->getUpscaler();
		if (!upscaler || !upscaler->isAvailable())
			return;

		UpscalerInputs inputs;
		inputs.color_input = resources.getTexture(color_input);
		inputs.color_output = resources.getTexture(GFXRID(UpscaledColor));
		inputs.depth = resources.getTexture(GFXRID(GBufferDepth));
		inputs.motion_vectors = resources.getTexture(GFXRID(MotionVectors));
		inputs.reset_history = reset_history;

		upscaler->evaluate(cmd_list, inputs);
	});
}
