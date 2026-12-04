#include "../common.h"

struct VSInput
{
	float2 uv : TEXCOORD0;
};

cbuffer Constants : register(b0)
{
	uint src_tex_id;
};

#define src_texture BINDLESS_TEX2D(src_tex_id)

float PSMain(VSInput input) : SV_Depth
{
	return src_texture.SampleLevel(point_clamp_sampler, input.uv, 0).r;
}
