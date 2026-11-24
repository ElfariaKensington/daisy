cbuffer Frame : register(b0) { row_major float4x4 mvp; float4 tint; float3 lightDir; float time; };
cbuffer Bones : register(b1) { float4 arr[8]; int count; float2 off; };
Texture2D tex : register(t0); Texture2D<float> shadow : register(t1); TextureCube cube : register(t2); Texture2DArray tarr : register(t3); StructuredBuffer<float4> sb : register(t4); Buffer<uint4> tb : register(t5); ByteAddressBuffer raw : register(t6);
SamplerState smp : register(s0); SamplerComparisonState cmp : register(s1);
struct VI { float3 pos : POSITION; float2 uv : TEXCOORD0; float4 col : COLOR0; uint id : SV_VertexID; uint inst : SV_InstanceID; };
struct VO { float4 pos : SV_Position; float2 uv : TEXCOORD0; float4 col : COLOR0; nointerpolation uint k : TEXCOORD1; };
VO vs_main(VI i) { VO o; o.pos = mul(float4(i.pos + float3(0, 0, 0.1) * i.inst, 1), mvp); o.uv = i.uv; o.col = i.col * tint; o.k = i.id; return o; }
VO vs_full(uint id : SV_VertexID) { VO o; o.uv = float2((id << 1) & 2, id & 2); o.pos = float4(o.uv * float2(2, -2) + float2(-1, 1), 0, 1); o.col = 1; o.k = id; return o; }
float4 ps_main(VO i) : SV_Target { return tex.Sample(smp, i.uv) * i.col; }
float4 ps_color(VO i) : SV_Target { return i.col; }
float4 ps_math(VO i) : SV_Target { float3 n = normalize(float3(i.uv * 2 - 1, 0.5)); float d = saturate(dot(n, lightDir)); float r = pow(d, 8) + sqrt(abs(n.x)) * frac(time) + exp2(-d) + log2(1 + d) + rcp(1 + d) + rsqrt(1 + d); float2 s; sincos(i.uv.x * 6, s.x, s.y); return float4(r * .2, s * .5 + .5, lerp(0, 1, d)); }
float4 ps_int(VO i) : SV_Target { uint2 p = uint2(i.pos.xy); uint h = p.x * 1664525u + p.y; h ^= h >> 7; h = (h << 5) | (h >> 27); int s = (int)h % 37; uint q = h / 11u; uint b = countbits(h) + firstbithigh(q) + reversebits(p.x); return float4((h & 255) / 255.0, abs(s) / 37.0, (q & 63) / 63.0, (b % 17) / 17.0); }
float4 ps_flow(VO i) : SV_Target { float4 a = 0; for (int k = 0; k < count; k++) { if (arr[k].w < 0) continue; if (arr[k].x > 5) break; a += arr[k] * (k + 1); } switch (i.k % 3) { case 0: a.x += .1; break; case 1: a.y += .2; break; default: a.z += .3; break; } if (a.w > 100) discard; return frac(a); }
float4 ps_idx(VO i) : SV_Target { float t[6]; for (int k = 0; k < 6; k++) t[k] = i.uv.x * k; return float4(t[(uint)(i.uv.y * 5.99)], arr[i.k & 7].xyz); }
float4 ps_tex(VO i) : SV_Target { float4 c = tex.SampleLevel(smp, i.uv, 1) + tex.SampleBias(smp, i.uv, 0.5) + tex.SampleGrad(smp, i.uv, ddx(i.uv), ddy(i.uv)) + tex.Load(int3(i.pos.xy, 0)) + tex.Gather(smp, i.uv); c += shadow.SampleCmpLevelZero(cmp, i.uv, 0.5) + cube.Sample(smp, float3(i.uv, 1)) + tarr.Sample(smp, float3(i.uv, 1)); uint w, h, l; tex.GetDimensions(0, w, h, l); return c / float(w + h + l); }
float4 ps_buf(VO i) : SV_Target { uint k = uint(i.pos.x) & 3; return sb[k] + tb[k] / 255.0 + asfloat(raw.Load4(k * 16)); }
struct M { float4 a : SV_Target0; float4 b : SV_Target1; float d : SV_Depth; };
M ps_mrt(VO i, bool f : SV_IsFrontFace) { M o; o.a = i.col; o.b = f ? float4(i.uv, 0, 1) : 0; o.d = i.uv.x; return o; }
float4 ps_clip(VO i) : SV_Target { clip(i.uv.x - 0.5); return 1; }
