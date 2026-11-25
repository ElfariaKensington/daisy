#import <Metal/Metal.h>
#include <stdio.h>
int main(int c,char**v){@autoreleasepool{id<MTLDevice>d=MTLCreateSystemDefaultDevice();id<MTLCommandQueue>q=[d newCommandQueue];
 float cb[18]={1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1,.25,.25};float tint[8]={1,1,1,1,0,1,0,1};
 struct{float p[3];uint32_t col;}vb[4]={{{9,9,0},0},{{-.5,-.5,.5},0xff0000ff},{{0,.5,.5},0xffffffff},{{.5,-.5,.5},0xffff0000}};float sz[1]={1};uint16_t ib[8]={7,7,0,1,2,0,0,0};
 int bad=0;for(int k=1;k<=3;k++){int t=k==3;NSError*e=nil;id<MTLLibrary>V=[d newLibraryWithURL:[NSURL fileURLWithPath:[NSString stringWithFormat:@"%s/vx_%016x_00000000000000aa.metallib",v[1],k]] error:&e],P=[d newLibraryWithURL:[NSURL fileURLWithPath:[NSString stringWithFormat:@"%s/ps_0000000000000009_00000000000000aa.metallib",v[1]]] error:&e];
 if(!V||!P){printf("lib %s\n",e.description.UTF8String);return 1;}
 MTLRenderPipelineDescriptor*r=[MTLRenderPipelineDescriptor new];r.vertexFunction=[V newFunctionWithName:V.functionNames[0]];r.fragmentFunction=[P newFunctionWithName:P.functionNames[0]];r.colorAttachments[0].pixelFormat=MTLPixelFormatRGBA8Unorm;
 id<MTLRenderPipelineState>s=[d newRenderPipelineStateWithDescriptor:r error:&e];if(!s){printf("pso %d %s\n",k,e.description.UTF8String);return 1;}
 cb[16]=t?8:.25;cb[17]=t?8:.25;uint32_t pr[64]={2,2,1,0,0,0};pr[8]=16;pr[9]=4;
 id<MTLBuffer>b[6]={[d newBufferWithBytes:cb length:72 options:0],[d newBufferWithBytes:tint length:32 options:0],[d newBufferWithBytes:pr length:256 options:0],[d newBufferWithBytes:ib length:16 options:0],[d newBufferWithBytes:vb length:64 options:0],[d newBufferWithBytes:sz length:4 options:0]};
 uint64_t ab[6];for(int i=0;i<6;i++)ab[i]=b[i].gpuAddress;
 MTLTextureDescriptor*td=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:64 height:64 mipmapped:NO];td.usage=MTLTextureUsageRenderTarget;td.storageMode=MTLStorageModeManaged;id<MTLTexture>T=[d newTextureWithDescriptor:td];
 MTLRenderPassDescriptor*rp=[MTLRenderPassDescriptor new];rp.colorAttachments[0].texture=T;rp.colorAttachments[0].loadAction=MTLLoadActionClear;rp.colorAttachments[0].clearColor=MTLClearColorMake(0,0,0,0);rp.colorAttachments[0].storeAction=MTLStoreActionStore;
 id<MTLCommandBuffer>cmd=[q commandBuffer];id<MTLRenderCommandEncoder>re=[cmd renderCommandEncoderWithDescriptor:rp];[re setRenderPipelineState:s];for(int i=0;i<6;i++)[re useResource:b[i] usage:MTLResourceUsageRead stages:MTLRenderStageVertex|MTLRenderStageFragment];
 [re setVertexBytes:ab length:48 atIndex:2];[re setFragmentBytes:ab length:48 atIndex:2];uint32_t a[5]={0};uint16_t z=0;[re setVertexBytes:a length:20 atIndex:4];[re setVertexBytes:&z length:2 atIndex:5];[re setFrontFacingWinding:MTLWindingClockwise];[re setCullMode:t&&!getenv("NC")?MTLCullModeBack:MTLCullModeNone];
 [re drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:t?768:36 instanceCount:1];[re endEncoding];id<MTLBlitCommandEncoder>be=[cmd blitCommandEncoder];[be synchronizeResource:T];[be endEncoding];[cmd commit];[cmd waitUntilCompleted];if(cmd.error){printf("ERR %s\n",cmd.error.description.UTF8String);return 1;}
 uint32_t px[4096];[T getBytes:px bytesPerRow:256 fromRegion:MTLRegionMake2D(0,0,64,64) mipmapLevel:0];int n=0;for(int i=0;i<4096;i++)n+=px[i]!=0;
 #define PX(x,y) px[(y)*64+(x)]
 if(!t)printf("gs %d: covered %d (want 768 = three 16x16) red %08x green %08x blue %08x\n",k,n,PX(16,48),PX(32,16),PX(48,48));
 else printf("tess: covered %d (flat would be 512) center %08x below-edge %08x\n",n,PX(32,36),PX(32,49));
 if(getenv("DRAW"))for(int y=8;y<56;y+=2){for(int x=8;x<56;x++)putchar(PX(x,y)?'#':'.');putchar(10);}
 }return 0;}}
