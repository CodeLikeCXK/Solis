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

float4 PSMain(VSInput input) : SV_Target
{
	return src_texture.SampleLevel(linear_clamp_sampler, input.uv, 0);
}
