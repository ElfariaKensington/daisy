// Tessellation and geometry stages. Every stage reads its own b0 and t0, so a mix-up between stages shows in the pixels.
cbuffer S : register(b0) { float4 k; };
Texture2D tx : register(t0);
struct VI { float3 p : POSITION; };
struct CP { float4 p : POS; };
CP vs_t(VI i) { CP o; o.p = float4(i.p.xy * k.x, 0, 1); return o; }
struct PC { float e[3] : SV_TessFactor; float in_ : SV_InsideTessFactor; };
PC hs_pc(InputPatch<CP, 3> ip) { PC o; o.e[0] = o.e[1] = o.e[2] = k.y; o.in_ = k.y; return o; }
[domain("tri")] [partitioning("integer")] [outputtopology("triangle_cw")] [outputcontrolpoints(3)] [patchconstantfunc("hs_pc")]
CP hs_t(InputPatch<CP, 3> ip, uint i : SV_OutputControlPointID) { CP o; o.p = ip[i].p; return o; }
struct DO { float4 pos : SV_Position; float4 c : COLOR0; };
[domain("tri")] DO ds_t(PC pc, float3 b : SV_DomainLocation, const OutputPatch<CP, 3> q) { DO o; o.pos = q[0].p * b.x + q[1].p * b.y + q[2].p * b.z; o.c = k * tx.Load(int3(0, 0, 0)); return o; }
float4 ps_t(DO i) : SV_Target { return i.c + float4(k.x, 0, 0, 0); }
CP vs_g(VI i) { CP o; o.p = float4(i.p.xy, 0, 1); return o; }
[maxvertexcount(4)] void gs_t(point CP p[1], inout TriangleStream<DO> s) { DO o; o.c = k; for (int j = 0; j < 4; j++) { o.pos = p[0].p + float4(j & 1 ? k.w : -k.w, j & 2 ? k.w : -k.w, 0, 0); s.Append(o); } }
