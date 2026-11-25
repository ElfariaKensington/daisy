// each stage has its own b0 through a root parameter visible to that stage alone; the domain stage's b0 scales the patch
#define RS "RootFlags(ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT),CBV(b0,visibility=SHADER_VISIBILITY_VERTEX),SRV(t0),CBV(b0,visibility=SHADER_VISIBILITY_HULL),CBV(b0,visibility=SHADER_VISIBILITY_GEOMETRY),CBV(b0,visibility=SHADER_VISIBILITY_DOMAIN)"
#ifdef DSB
cbuffer E:register(b0){float2 dk;}; static float4x4 m; static float2 sz;
#else
cbuffer C:register(b0){float4x4 m;float2 sz;};
#endif
StructuredBuffer<float4> tint:register(t0);
struct V{float3 p:POSITION;float4 c:COLOR0;float s:SIZE;};
struct O{float4 p:SV_Position;float4 c:COLOR0;float s:SIZE;};
O vs(V i,uint id:SV_InstanceID){O o;o.p=mul(m,float4(i.p,1));o.p.x+=id*0.5;o.c=i.c;o.s=i.s;return o;}
struct G{float4 p:SV_Position;float4 c:COLOR0;float2 uv:TEXCOORD0;};
[maxvertexcount(6)] void gs(point O i[1],uint pid:SV_PrimitiveID,inout TriangleStream<G> st){G g;
 for(uint k=0;k<4;k++){float2 q=float2(k&1,k>>1);g.p=i[0].p+float4((q*2-1)*sz*i[0].s,0,0);g.c=i[0].c*tint[pid&1];g.uv=q;st.Append(g);} st.RestartStrip();}
float4 ps(G i):SV_Target{return i.c;}
struct H{float4 p:CP;float4 c:COLOR0;};
struct F{float e[3]:SV_TessFactor;float n:SV_InsideTessFactor;};
F pc(InputPatch<O,3> i){F f;f.e[0]=f.e[1]=f.e[2]=sz.x;f.n=sz.y;return f;}
[domain("tri")][partitioning("fractional_odd")][outputtopology("triangle_cw")][outputcontrolpoints(3)][patchconstantfunc("pc")]
H hs(InputPatch<O,3> i,uint k:SV_OutputControlPointID){H h;h.p=i[k].p;h.c=i[k].c;return h;}
struct D{float4 p:SV_Position;float4 c:COLOR0;};
[domain("tri")] D ds(F f,float3 b:SV_DomainLocation,const OutputPatch<H,3> i){D d;d.p=i[0].p*b.x+i[1].p*b.y+i[2].p*b.z;d.p.xy*=1+0.3*(b.x*b.y+b.y*b.z+b.z*b.x);d.c=i[0].c*b.x+i[1].c*b.y+i[2].c*b.z;
#ifdef DSB
d.p.xy*=dk.x;
#endif
return d;}
float4 ps2(O i):SV_Target{return i.c;}
// a mesh shader: three threads write one corner each of a triangle over 1536 of the 4096 pixels, colored from the root SRV
struct MV{float4 p:SV_Position;float4 c:COLOR0;};
[outputtopology("triangle")][numthreads(3,1,1)] void ms(uint t:SV_GroupThreadID,out vertices MV v[3],out indices uint3 x[1]){SetMeshOutputCounts(3,1);float2 q[3]={float2(-1,-1),float2(-1,3),float2(0,-1)};v[t].p=float4(q[t],0,1);v[t].c=tint[1];if(t==0)x[0]=uint3(0,1,2);}
float4 ps3(MV i):SV_Target{return i.c;}
