#pragma once
#ifndef SOLIS_BINDLESS_H
#define SOLIS_BINDLESS_H

#define LINEAR_WRAP_SAMPLER_BINDLESS_ID 0
#define LINEAR_CLAMP_SAMPLER_BINDLESS_ID 1
#define POINT_WRAP_SAMPLER_BINDLESS_ID 2
#define POINT_CLAMP_SAMPLER_BINDLESS_ID 3
#define SHADOW_WRAP_SAMPLER_BINDLESS_ID 4
#define SHADOW_CLAMP_SAMPLER_BINDLESS_ID 5

// Must match in code
#ifdef DX12_SM62_BINDLESS
	SamplerState g_bindless_samplers[] : register(s0, space1);
	SamplerComparisonState g_bindless_cmp_samplers[] : register(s0, space2);

	Texture2D<float4> g_bindless_tex2d_f4[] : register(t0, space10);
	Texture2D<float> g_bindless_tex2d_f1[] : register(t0, space11);
	Texture2D<float2> g_bindless_tex2d_f2[] : register(t0, space12);
	Texture2D<uint> g_bindless_tex2d_u1[] : register(t0, space13);
	Texture2D<int2> g_bindless_tex2d_i2[] : register(t0, space14);
	Texture2DArray<float4> g_bindless_tex2d_array_f4[] : register(t0, space15);
	TextureCube<float4> g_bindless_texcube_f4[] : register(t0, space16);
	Texture3D<float4> g_bindless_tex3d_f4[] : register(t0, space17);
	ByteAddressBuffer g_bindless_bab[] : register(t0, space18);
	Texture3D<float> g_bindless_tex3d_f1[] : register(t0, space19);

	RWByteAddressBuffer g_bindless_rwbab[] : register(u0, space20);
	RWTexture2D<float> g_bindless_rwtex2d_f1[] : register(u0, space21);
	RWTexture2D<float2> g_bindless_rwtex2d_f2[] : register(u0, space22);
	RWTexture2D<float3> g_bindless_rwtex2d_f3[] : register(u0, space23);
	RWTexture2D<float4> g_bindless_rwtex2d_f4[] : register(u0, space24);
	RWTexture2D<int2> g_bindless_rwtex2d_i2[] : register(u0, space25);
	RWTexture2DArray<float2> g_bindless_rwtex2d_array_f2[] : register(u0, space26);
	RWTexture2DArray<float4> g_bindless_rwtex2d_array_f4[] : register(u0, space27);
	RWTexture3D<float4> g_bindless_rwtex3d_f4[] : register(u0, space28);
	globallycoherent RWByteAddressBuffer g_bindless_coherent_rwbab[] : register(u0, space29);

	StructuredBuffer<uint> g_bindless_sb_uint[] : register(t0, space30);
	StructuredBuffer<float4> g_bindless_sb_float4[] : register(t0, space31);
	RWStructuredBuffer<uint> g_bindless_rwsb_uint[] : register(u0, space50);
	RWStructuredBuffer<float4> g_bindless_rwsb_float4[] : register(u0, space51);

	#define BINDLESS_SAMPLER(idx) g_bindless_samplers[NonUniformResourceIndex(idx)]
	#define BINDLESS_CMP_SAMPLER(idx) g_bindless_cmp_samplers[NonUniformResourceIndex(idx)]

	#define BINDLESS_TEX2D(idx) g_bindless_tex2d_f4[NonUniformResourceIndex(idx)]
	#define BINDLESS_TEX2D_F1(idx) g_bindless_tex2d_f1[NonUniformResourceIndex(idx)]
	#define BINDLESS_TEX2D_F2(idx) g_bindless_tex2d_f2[NonUniformResourceIndex(idx)]
	#define BINDLESS_TEX2D_U1(idx) g_bindless_tex2d_u1[NonUniformResourceIndex(idx)]
	#define BINDLESS_TEX2D_I2(idx) g_bindless_tex2d_i2[NonUniformResourceIndex(idx)]
	#define BINDLESS_TEX2D_ARRAY(idx) g_bindless_tex2d_array_f4[NonUniformResourceIndex(idx)]
	#define BINDLESS_TEXCUBE(idx) g_bindless_texcube_f4[NonUniformResourceIndex(idx)]
	#define BINDLESS_TEX3D(idx) g_bindless_tex3d_f4[NonUniformResourceIndex(idx)]
	#define BINDLESS_TEX3D_F1(idx) g_bindless_tex3d_f1[NonUniformResourceIndex(idx)]
	#define BINDLESS_BAB(idx) g_bindless_bab[NonUniformResourceIndex(idx)]

	#define BINDLESS_RWBAB(idx) g_bindless_rwbab[NonUniformResourceIndex(idx)]
	#define BINDLESS_RWTEX2D_F1(idx) g_bindless_rwtex2d_f1[NonUniformResourceIndex(idx)]
	#define BINDLESS_RWTEX2D_F2(idx) g_bindless_rwtex2d_f2[NonUniformResourceIndex(idx)]
	#define BINDLESS_RWTEX2D_F3(idx) g_bindless_rwtex2d_f3[NonUniformResourceIndex(idx)]
	#define BINDLESS_RWTEX2D_F4(idx) g_bindless_rwtex2d_f4[NonUniformResourceIndex(idx)]
	#define BINDLESS_RWTEX2D_I2(idx) g_bindless_rwtex2d_i2[NonUniformResourceIndex(idx)]
	#define BINDLESS_RWTEX2D_ARRAY_F2(idx) g_bindless_rwtex2d_array_f2[NonUniformResourceIndex(idx)]
	#define BINDLESS_RWTEX2D_ARRAY_F4(idx) g_bindless_rwtex2d_array_f4[NonUniformResourceIndex(idx)]
	#define BINDLESS_RWTEX3D_F4(idx) g_bindless_rwtex3d_f4[NonUniformResourceIndex(idx)]
	#define BINDLESS_COHERENT_RWBAB(idx) g_bindless_coherent_rwbab[NonUniformResourceIndex(idx)]

	#define BINDLESS_SB_DECL(type, space_idx) \
		StructuredBuffer<type> g_bindless_sb_##type[] : register(t0, space##space_idx);
	#define BINDLESS_RWSB_DECL(type, space_idx) \
		RWStructuredBuffer<type> g_bindless_rwsb_##type[] : register(u0, space##space_idx);
	#define BINDLESS_COHERENT_RWSB_DECL(type, space_idx) \
		globallycoherent RWStructuredBuffer<type> g_bindless_coherent_rwsb_##type[] : register(u0, space##space_idx);

	#define BINDLESS_SB(type, idx) g_bindless_sb_##type[NonUniformResourceIndex(idx)]
	#define BINDLESS_RWSB(type, idx) g_bindless_rwsb_##type[NonUniformResourceIndex(idx)]
	#define BINDLESS_COHERENT_RWSB(type, idx) g_bindless_coherent_rwsb_##type[NonUniformResourceIndex(idx)]

	#define BINDLESS_SB_UINT(idx) g_bindless_sb_uint[NonUniformResourceIndex(idx)]
	#define BINDLESS_SB_FLOAT4(idx) g_bindless_sb_float4[NonUniformResourceIndex(idx)]
	#define BINDLESS_RWSB_UINT(idx) g_bindless_rwsb_uint[NonUniformResourceIndex(idx)]
	#define BINDLESS_RWSB_FLOAT4(idx) g_bindless_rwsb_float4[NonUniformResourceIndex(idx)]

	#define linear_wrap_sampler g_bindless_samplers[LINEAR_WRAP_SAMPLER_BINDLESS_ID]
	#define linear_clamp_sampler g_bindless_samplers[LINEAR_CLAMP_SAMPLER_BINDLESS_ID]
	#define point_wrap_sampler g_bindless_samplers[POINT_WRAP_SAMPLER_BINDLESS_ID]
	#define point_clamp_sampler g_bindless_samplers[POINT_CLAMP_SAMPLER_BINDLESS_ID]
	#define shadow_wrap_sampler g_bindless_cmp_samplers[SHADOW_WRAP_SAMPLER_BINDLESS_ID]
	#define shadow_clamp_sampler g_bindless_cmp_samplers[SHADOW_CLAMP_SAMPLER_BINDLESS_ID]
#else
	#define BINDLESS_SAMPLER(idx) ((SamplerState)SamplerDescriptorHeap[idx])
	#define BINDLESS_CMP_SAMPLER(idx) ((SamplerComparisonState)SamplerDescriptorHeap[idx])

	#define BINDLESS_TEX2D(idx) ((Texture2D<float4>)ResourceDescriptorHeap[idx])
	#define BINDLESS_TEX2D_F1(idx) ((Texture2D<float>)ResourceDescriptorHeap[idx])
	#define BINDLESS_TEX2D_F2(idx) ((Texture2D<float2>)ResourceDescriptorHeap[idx])
	#define BINDLESS_TEX2D_U1(idx) ((Texture2D<uint>)ResourceDescriptorHeap[idx])
	#define BINDLESS_TEX2D_I2(idx) ((Texture2D<int2>)ResourceDescriptorHeap[idx])
	#define BINDLESS_TEX2D_ARRAY(idx) ((Texture2DArray<float4>)ResourceDescriptorHeap[idx])
	#define BINDLESS_TEXCUBE(idx) ((TextureCube<float4>)ResourceDescriptorHeap[idx])
	#define BINDLESS_TEX3D(idx) ((Texture3D<float4>)ResourceDescriptorHeap[idx])
	#define BINDLESS_TEX3D_F1(idx) ((Texture3D<float>)ResourceDescriptorHeap[idx])
	#define BINDLESS_BAB(idx) ((ByteAddressBuffer)ResourceDescriptorHeap[idx])

	#define BINDLESS_RWBAB(idx) ((RWByteAddressBuffer)ResourceDescriptorHeap[idx])
	#define BINDLESS_RWTEX2D_F1(idx) ((RWTexture2D<float>)ResourceDescriptorHeap[idx])
	#define BINDLESS_RWTEX2D_F2(idx) ((RWTexture2D<float2>)ResourceDescriptorHeap[idx])
	#define BINDLESS_RWTEX2D_F3(idx) ((RWTexture2D<float3>)ResourceDescriptorHeap[idx])
	#define BINDLESS_RWTEX2D_F4(idx) ((RWTexture2D<float4>)ResourceDescriptorHeap[idx])
	#define BINDLESS_RWTEX2D_I2(idx) ((RWTexture2D<int2>)ResourceDescriptorHeap[idx])
	#define BINDLESS_RWTEX2D_ARRAY_F2(idx) ((RWTexture2DArray<float2>)ResourceDescriptorHeap[idx])
	#define BINDLESS_RWTEX2D_ARRAY_F4(idx) ((RWTexture2DArray<float4>)ResourceDescriptorHeap[idx])
	#define BINDLESS_RWTEX3D_F4(idx) ((RWTexture3D<float4>)ResourceDescriptorHeap[idx])
	#define BINDLESS_COHERENT_RWBAB(idx) ((globallycoherent RWByteAddressBuffer)ResourceDescriptorHeap[idx])

	#define BINDLESS_SB_DECL(type, space_idx)
	#define BINDLESS_RWSB_DECL(type, space_idx)
	#define BINDLESS_COHERENT_RWSB_DECL(type, space_idx)

	#define BINDLESS_SB(type, idx) ((StructuredBuffer<type>)ResourceDescriptorHeap[idx])
	#define BINDLESS_RWSB(type, idx) ((RWStructuredBuffer<type>)ResourceDescriptorHeap[idx])
	#define BINDLESS_COHERENT_RWSB(type, idx) ((globallycoherent RWStructuredBuffer<type>)ResourceDescriptorHeap[idx])

	#define BINDLESS_SB_UINT(idx) ((StructuredBuffer<uint>)ResourceDescriptorHeap[idx])
	#define BINDLESS_SB_FLOAT4(idx) ((StructuredBuffer<float4>)ResourceDescriptorHeap[idx])
	#define BINDLESS_RWSB_UINT(idx) ((RWStructuredBuffer<uint>)ResourceDescriptorHeap[idx])
	#define BINDLESS_RWSB_FLOAT4(idx) ((RWStructuredBuffer<float4>)ResourceDescriptorHeap[idx])

	#ifndef RAY_TRACING_SHADER
	static SamplerState linear_wrap_sampler = SamplerDescriptorHeap[LINEAR_WRAP_SAMPLER_BINDLESS_ID];
	static SamplerState linear_clamp_sampler = SamplerDescriptorHeap[LINEAR_CLAMP_SAMPLER_BINDLESS_ID];
	static SamplerState point_wrap_sampler = SamplerDescriptorHeap[POINT_WRAP_SAMPLER_BINDLESS_ID];
	static SamplerState point_clamp_sampler = SamplerDescriptorHeap[POINT_CLAMP_SAMPLER_BINDLESS_ID];
	static SamplerComparisonState shadow_wrap_sampler = SamplerDescriptorHeap[SHADOW_WRAP_SAMPLER_BINDLESS_ID];
	static SamplerComparisonState shadow_clamp_sampler = SamplerDescriptorHeap[SHADOW_CLAMP_SAMPLER_BINDLESS_ID];
	#else
	#define linear_wrap_sampler ((SamplerState)SamplerDescriptorHeap[LINEAR_WRAP_SAMPLER_BINDLESS_ID])
	#define linear_clamp_sampler ((SamplerState)SamplerDescriptorHeap[LINEAR_CLAMP_SAMPLER_BINDLESS_ID])
	#define point_wrap_sampler ((SamplerState)SamplerDescriptorHeap[POINT_WRAP_SAMPLER_BINDLESS_ID])
	#define point_clamp_sampler ((SamplerState)SamplerDescriptorHeap[POINT_CLAMP_SAMPLER_BINDLESS_ID])
	#define shadow_wrap_sampler ((SamplerComparisonState)SamplerDescriptorHeap[SHADOW_WRAP_SAMPLER_BINDLESS_ID])
	#define shadow_clamp_sampler ((SamplerComparisonState)SamplerDescriptorHeap[SHADOW_CLAMP_SAMPLER_BINDLESS_ID])
	#endif
#endif

#ifndef RAY_TRACING_SHADER
float4 SampleTexture(uint index, float2 uv)
{
    return BINDLESS_TEX2D(index).Sample(linear_wrap_sampler, uv);
}

float4 SampleTexture(uint index, float2 uv, SamplerState sampler)
{
    return BINDLESS_TEX2D(index).Sample(sampler, uv);
}

float4 SampleTextureArray(uint index, float3 uvw, SamplerState sampler)
{
    return BINDLESS_TEX2D_ARRAY(index).Sample(sampler, uvw);
}
#endif

float4 SampleTextureLevel(uint index, float2 uv, int lod)
{
    return BINDLESS_TEX2D(index).SampleLevel(linear_wrap_sampler, uv, lod);
}


float4 SampleTextureLevel(uint index, float2 uv, int lod, SamplerState sampler)
{
    return BINDLESS_TEX2D(index).SampleLevel(sampler, uv, lod);
}
#endif