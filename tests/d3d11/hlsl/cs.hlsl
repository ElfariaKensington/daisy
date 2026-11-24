RWStructuredBuffer<uint> o : register(u0); RWTexture2D<float4> img : register(u1); RWByteAddressBuffer rb : register(u2); StructuredBuffer<uint> src : register(t0);
groupshared uint g[64]; cbuffer C : register(b0) { uint n; };
[numthreads(64, 1, 1)] void cs_sum(uint3 id : SV_DispatchThreadID, uint gi : SV_GroupIndex) { g[gi] = src[id.x] * n; GroupMemoryBarrierWithGroupSync(); uint s = 0; for (uint k = 0; k <= gi; k++) s += g[k]; o[id.x] = s; uint old; InterlockedAdd(o[1000], src[id.x], old); rb.Store(id.x * 4, s ^ 0xff); }
[numthreads(8, 8, 1)] void cs_img(uint3 id : SV_DispatchThreadID) { img[id.xy] = float4(id.xy / 64.0, 0.25, 1); }
