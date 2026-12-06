/* SPDX-License-Identifier: MIT */
/* PC back end of include/b64/gpu.h: OpenGL 3.3 core or OpenGL ES 3.0. It
 * draws the submissions the cart's RDP gets, as the host's software
 * rasteriser does (docs/design/render.md 6.1), at any picture size:
 *   - each TMEM-shaped piece with its TLUT (and a filtered CI8 cut-out's
 *     edge colour in entry 255) becomes an RGBA8 texture, kept by the
 *     piece's addresses and checked against its bytes at every material
 *     (the engine reuses an address for other texels within a frame, as
 *     the RDP's loads allow);
 *   - FILTER (TEXTURES SMOOTH) samples it linearly, else nearest (SHARP and
 *     the 2D layer); WRAP_S/T repeat, else clamp to the edge;
 *   - the combiner's texel x vertex colour / 256, the colour screen-linear
 *     (noperspective where GLSL has it), s and t perspective-correct;
 *   - alpha compare at 128 for cut-outs, BLEND33/66 as constant-alpha
 *     blends that test depth and do not write it, NO_DEPTH, DECAL's depth
 *     1/128 nearer, the depth buffer linear in 1/depth;
 *   - scissor, viewports of a split view, tints, the depth clear.
 * Differences from the host: no 5-bit dither (8 bits per channel), GL's
 * four-texel filter in place of the RDP's three, the frame buffer read at 8
 * bits by the blends. Counts are the host's (same rules), times 0. */
#include <stdio.h>
#include <string.h>
#include <SDL.h>
#include <SDL_opengl.h>
#include "b64/gpu.h"
#include "b64/limits.h"
#include "engine/core/sys.h"
#include "engine/core/log.h"
#include "plat/sdl/pc.h"

#define GLFUNCS(X) \
 X(void,GenVertexArrays,(GLsizei,GLuint *)) X(void,BindVertexArray,(GLuint)) \
 X(void,GenBuffers,(GLsizei,GLuint *)) X(void,BindBuffer,(GLenum,GLuint)) \
 X(void,BufferData,(GLenum,GLsizeiptr,const void *,GLenum)) X(void,BufferSubData,(GLenum,GLintptr,GLsizeiptr,const void *)) \
 X(void,VertexAttribPointer,(GLuint,GLint,GLenum,GLboolean,GLsizei,const void *)) X(void,EnableVertexAttribArray,(GLuint)) \
 X(GLuint,CreateShader,(GLenum)) X(void,ShaderSource,(GLuint,GLsizei,const GLchar *const *,const GLint *)) \
 X(void,CompileShader,(GLuint)) X(void,GetShaderiv,(GLuint,GLenum,GLint *)) \
 X(void,GetShaderInfoLog,(GLuint,GLsizei,GLsizei *,GLchar *)) X(GLuint,CreateProgram,(void)) \
 X(void,AttachShader,(GLuint,GLuint)) X(void,BindAttribLocation,(GLuint,GLuint,const GLchar *)) \
 X(void,LinkProgram,(GLuint)) X(void,GetProgramiv,(GLuint,GLenum,GLint *)) \
 X(void,GetProgramInfoLog,(GLuint,GLsizei,GLsizei *,GLchar *)) X(void,UseProgram,(GLuint)) \
 X(GLint,GetUniformLocation,(GLuint,const GLchar *)) X(void,Uniform1i,(GLint,GLint)) \
 X(void,Uniform1f,(GLint,GLfloat)) X(void,Uniform4f,(GLint,GLfloat,GLfloat,GLfloat,GLfloat)) \
 X(void,GenTextures,(GLsizei,GLuint *)) X(void,BindTexture,(GLenum,GLuint)) \
 X(void,TexImage2D,(GLenum,GLint,GLint,GLsizei,GLsizei,GLint,GLenum,GLenum,const void *)) \
 X(void,TexParameteri,(GLenum,GLenum,GLint)) X(void,ActiveTexture,(GLenum)) \
 X(void,GenSamplers,(GLsizei,GLuint *)) X(void,SamplerParameteri,(GLuint,GLenum,GLint)) X(void,BindSampler,(GLuint,GLuint)) \
 X(void,GenFramebuffers,(GLsizei,GLuint *)) X(void,BindFramebuffer,(GLenum,GLuint)) \
 X(void,DeleteFramebuffers,(GLsizei,const GLuint *)) X(void,GenRenderbuffers,(GLsizei,GLuint *)) \
 X(void,DeleteRenderbuffers,(GLsizei,const GLuint *)) X(void,BindRenderbuffer,(GLenum,GLuint)) \
 X(void,RenderbufferStorage,(GLenum,GLenum,GLsizei,GLsizei)) \
 X(void,FramebufferRenderbuffer,(GLenum,GLenum,GLenum,GLuint)) X(GLenum,CheckFramebufferStatus,(GLenum)) \
 X(void,FramebufferTexture2D,(GLenum,GLenum,GLenum,GLuint,GLint)) \
 X(void,BlitFramebuffer,(GLint,GLint,GLint,GLint,GLint,GLint,GLint,GLint,GLbitfield,GLenum)) \
 X(void,Viewport,(GLint,GLint,GLsizei,GLsizei)) X(void,Scissor,(GLint,GLint,GLsizei,GLsizei)) \
 X(void,Enable,(GLenum)) X(void,Disable,(GLenum)) X(void,DepthFunc,(GLenum)) X(void,DepthMask,(GLboolean)) \
 X(void,BlendFunc,(GLenum,GLenum)) X(void,BlendColor,(GLfloat,GLfloat,GLfloat,GLfloat)) \
 X(void,ClearColor,(GLfloat,GLfloat,GLfloat,GLfloat)) X(void,Clear,(GLbitfield)) \
 X(void,DrawArrays,(GLenum,GLint,GLsizei)) X(void,ReadPixels,(GLint,GLint,GLsizei,GLsizei,GLenum,GLenum,void *)) \
 X(void,PixelStorei,(GLenum,GLint)) X(const GLubyte *,GetString,(GLenum)) X(void,Finish,(void))
#define DECLARE(r,n,a) r (APIENTRY *n) a;
static struct { GLFUNCS(DECLARE) } gl;
#undef DECLARE

enum { W=B64_WIDTH, H=B64_HEIGHT };
/* One vertex in clip space (x, y, z, w), s and t over the piece (0..1 a
 * repeat), the colour 0..255 (times 1/256 in the shader). */
typedef struct { float x,y,z,w,u,v; uint8_t r,g,b,a; } vtx_t;
#define BATCH 49152u            /* vertices before a draw */
#define STREAM (8u*BATCH)       /* the vertex buffer, refilled from its start when full */
static vtx_t batch[BATCH];
static unsigned batched,streamed;
/* The draw state of a batch. */
enum { DEPTH_WRITE, DEPTH_TEST, DEPTH_NONE };
typedef struct {
 GLuint tex; uint8_t sampler,depth,blend,cut;
 float flat[4];               /* times the texel (an untextured material's colour) */
} state_t;
static state_t cur;
static int have_state;
static GLuint program,vao,vbo,fbo,rb_colour,rb_depth,white,soft,samplers[8];
static GLint u_flat,u_cut,u_tex;
static int pic_w=W,pic_h=H,pic_alloc_w,pic_alloc_h,shown;
/* Mirrors of the host back end's state. */
static b64_gpu_view_t view;
static b64_gpu_material_t material;
static GLuint material_tex;   /* the material's texels, taken when it is set (the RDP's TMEM load) */
static b64_gpu_counts_t counts;
static const uint8_t *loaded_texels,*loaded_tlut,*loaded_edge;
static int in_frame,clip_left,clip_top,clip_right=W,clip_bottom=H;
static int vp_shift=-1; static int32_t vp_kx,frame_horizon_q8;
static uint32_t frame_number;
/* Render targets (b64_gpu_target): one GL texture and frame buffer per
 * target address, drawn at B64_GPU_TARGET square; `target` the one being
 * drawn into (-1 none), `material_rows` the row of the target a RGBA16
 * material's piece starts at. */
#define TARGETS 8
static struct { const uint16_t *pixels; GLuint tex,fbo,depth; } targets[TARGETS];
static int target=-1;
static unsigned material_rows;

static void gl_fatal(const char *what)
{ sys_error("gl: %s",what); }
static GLuint shader(GLenum type,const char *head,const char *body)
{
 const char *src[2]={head,body}; GLuint s=gl.CreateShader(type); GLint ok=0; char text[512];
 gl.ShaderSource(s,2,src,NULL); gl.CompileShader(s); gl.GetShaderiv(s,GL_COMPILE_STATUS,&ok);
 if(!ok) { gl.GetShaderInfoLog(s,sizeof(text),NULL,text); log_printf("gl: shader: %s\n",text); gl_fatal("shader compile"); }
 return s;
}
static const char vs_body[]=
 "in vec4 a_pos; in vec2 a_uv; in vec4 a_col;\n"
 "out vec2 v_uv; NOPERSP out vec3 v_col;\n"
 "void main() { gl_Position=a_pos; v_uv=a_uv; v_col=a_col.rgb*(1.0/256.0); }\n";
static const char fs_body[]=
 "uniform sampler2D u_tex; uniform vec4 u_flat; uniform float u_cut;\n"
 "in vec2 v_uv; NOPERSP in vec3 v_col; out vec4 o_col;\n"
 "void main() { vec4 t=texture(u_tex,v_uv)*u_flat; if(t.a<u_cut) discard; o_col=vec4(t.rgb*v_col,1.0); }\n";
int pc_gl_boot(int es)
{
 static const uint8_t one[4]={255,255,255,255};
 const char *head=es ? "#version 300 es\nprecision highp float;\n#define NOPERSP\n" : "#version 330 core\n#define NOPERSP noperspective\n";
 GLint ok=0; unsigned i; char text[512];
#define LOAD(r,n,a) { void *p=SDL_GL_GetProcAddress("gl" #n); if(!p) { log_printf("gl: no gl" #n "\n"); return -1; } memcpy(&gl.n,&p,sizeof(p)); }
 GLFUNCS(LOAD)
#undef LOAD
 log_printf("gl: %s, %s\n",(const char *)gl.GetString(GL_RENDERER),(const char *)gl.GetString(GL_VERSION));
 program=gl.CreateProgram();
 gl.AttachShader(program,shader(GL_VERTEX_SHADER,head,vs_body));
 gl.AttachShader(program,shader(GL_FRAGMENT_SHADER,head,fs_body));
 gl.BindAttribLocation(program,0,"a_pos"); gl.BindAttribLocation(program,1,"a_uv"); gl.BindAttribLocation(program,2,"a_col");
 gl.LinkProgram(program); gl.GetProgramiv(program,GL_LINK_STATUS,&ok);
 if(!ok) { gl.GetProgramInfoLog(program,sizeof(text),NULL,text); log_printf("gl: link: %s\n",text); gl_fatal("program link"); }
 u_flat=gl.GetUniformLocation(program,"u_flat"); u_cut=gl.GetUniformLocation(program,"u_cut"); u_tex=gl.GetUniformLocation(program,"u_tex");
 gl.UseProgram(program); gl.Uniform1i(u_tex,0);
 gl.GenVertexArrays(1,&vao); gl.BindVertexArray(vao);
 gl.GenBuffers(1,&vbo); gl.BindBuffer(GL_ARRAY_BUFFER,vbo);
 gl.BufferData(GL_ARRAY_BUFFER,(GLsizeiptr)(STREAM*sizeof(vtx_t)),NULL,GL_STREAM_DRAW);
 gl.VertexAttribPointer(0,4,GL_FLOAT,GL_FALSE,sizeof(vtx_t),(const void *)offsetof(vtx_t,x));
 gl.VertexAttribPointer(1,2,GL_FLOAT,GL_FALSE,sizeof(vtx_t),(const void *)offsetof(vtx_t,u));
 gl.VertexAttribPointer(2,4,GL_UNSIGNED_BYTE,GL_FALSE,sizeof(vtx_t),(const void *)offsetof(vtx_t,r));
 for(i=0;i<3;++i)gl.EnableVertexAttribArray(i);
 /* Samplers by bit: 1 linear, 2 repeat s, 4 repeat t. */
 gl.GenSamplers(8,samplers);
 for(i=0;i<8;++i) {
  GLint f=i&1u ? GL_LINEAR : GL_NEAREST;
  gl.SamplerParameteri(samplers[i],GL_TEXTURE_MIN_FILTER,f); gl.SamplerParameteri(samplers[i],GL_TEXTURE_MAG_FILTER,f);
  gl.SamplerParameteri(samplers[i],GL_TEXTURE_WRAP_S,i&2u ? GL_REPEAT : GL_CLAMP_TO_EDGE);
  gl.SamplerParameteri(samplers[i],GL_TEXTURE_WRAP_T,i&4u ? GL_REPEAT : GL_CLAMP_TO_EDGE);
 }
 gl.ActiveTexture(GL_TEXTURE0);
 gl.PixelStorei(GL_UNPACK_ALIGNMENT,1); gl.PixelStorei(GL_PACK_ALIGNMENT,1);
 gl.GenTextures(1,&white); gl.BindTexture(GL_TEXTURE_2D,white);
 gl.TexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,1,1,0,GL_RGBA,GL_UNSIGNED_BYTE,one);
 gl.GenTextures(1,&soft); gl.BindTexture(GL_TEXTURE_2D,soft);
 gl.TexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,W,H,0,GL_RGBA,GL_UNSIGNED_BYTE,NULL);
 gl.GenFramebuffers(1,&fbo);
 pc_gl_size(pic_w,pic_h);
 return 0;
}
/* The picture's frame buffer: RGBA8 and 24-bit depth (1/depth is linear
 * in it, with steps finer than the cart's three 15-bit bands). */
void pc_gl_size(int w,int h)
{
 if(in_frame)sys_error("gl: picture resized inside a frame");
 if(w<W/4 || h<H/4 || w>8192 || h>8192)sys_error("gl: picture %dx%d",w,h);
 pic_w=w; pic_h=h;
 if(!gl.GenRenderbuffers || (w==pic_alloc_w && h==pic_alloc_h))return;
 if(rb_colour) { gl.DeleteRenderbuffers(1,&rb_colour); gl.DeleteRenderbuffers(1,&rb_depth); }
 gl.GenRenderbuffers(1,&rb_colour); gl.BindRenderbuffer(GL_RENDERBUFFER,rb_colour);
 gl.RenderbufferStorage(GL_RENDERBUFFER,GL_RGBA8,w,h);
 gl.GenRenderbuffers(1,&rb_depth); gl.BindRenderbuffer(GL_RENDERBUFFER,rb_depth);
 gl.RenderbufferStorage(GL_RENDERBUFFER,GL_DEPTH_COMPONENT24,w,h);
 gl.BindFramebuffer(GL_FRAMEBUFFER,fbo);
 gl.FramebufferRenderbuffer(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_RENDERBUFFER,rb_colour);
 gl.FramebufferRenderbuffer(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_RENDERBUFFER,rb_depth);
 if(gl.CheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE)gl_fatal("frame buffer incomplete");
 pic_alloc_w=w; pic_alloc_h=h; shown=0;
 log_printf("gl: picture %dx%d\n",w,h);
}
void pc_gl_picture_size(int *w,int *h) { *w=pic_w; *h=pic_h; }

/* ---- textures ---- */
#define TEX_SLOTS 4096u
#define TEX_WAYS 4u
typedef struct {
 const uint8_t *texels,*tlut,*edge;
 uint16_t width,rows; uint8_t format,used;
 uint32_t hash,frame;
 GLuint tex;
} tex_t;
static tex_t texes[TEX_SLOTS];
/* The largest piece: 4 KiB of TMEM at 4 bits a texel. */
static uint8_t rgba[8192u*4u];
static void flush(void);
static int is_ramp(const b64_gpu_material_t *m) { return m->format==B64_GPU_I4 || m->format==B64_GPU_IA4; }
static const uint8_t *edge_of(const b64_gpu_material_t *m)
{ return m->format==B64_GPU_CI8 && (m->flags&B64_GPU_FILTER) ? m->edge : NULL; }
static unsigned pitch_of(const b64_gpu_material_t *m)
{
 if(m->format==B64_GPU_RGBA16)return 2u*m->width;
 return m->format==B64_GPU_CI8 ? (m->width+7u)&~7u : (((m->width+1u)>>1)+7u)&~7u;
}
static unsigned tlut_bytes(const b64_gpu_material_t *m)
{ return is_ramp(m) ? 4u : m->format==B64_GPU_CI8 ? 512u : 32u; }
static uint32_t mix(uint32_t h,const uint8_t *p,unsigned n)
{
 uint32_t w; unsigned i;
 for(i=0;i+4u<=n;i+=4u) { memcpy(&w,p+i,4); h=((h<<5|h>>27)^w)*0x9E3779B1u; }
 for(;i<n;++i)h=((h<<5|h>>27)^p[i])*0x9E3779B1u;
 return h;
}
static uint32_t content(const b64_gpu_material_t *m,const uint8_t *edge)
{
 uint32_t h=mix(0x811C9DC5u,m->texels,pitch_of(m)*m->rows);
 h=mix(h,m->tlut,tlut_bytes(m));
 return edge ? mix(h,edge,2) : h;
}
static unsigned expand5(unsigned c5) { return c5<<3|c5>>2; }
/* The piece as the texture unit gives its texels (host gpu.c fetch, the
 * ramp applied per texel). */
static void decode(const b64_gpu_material_t *m,const uint8_t *edge)
{
 unsigned pitch=pitch_of(m),s,t,k;
 unsigned lo=(unsigned)m->tlut[0]<<8|m->tlut[1],hi=(unsigned)m->tlut[2]<<8|m->tlut[3];
 for(t=0;t<m->rows;++t)for(s=0;s<m->width;++s) {
  uint8_t *o=rgba+4u*(t*m->width+s); unsigned index;
  if(m->format==B64_GPU_CI8)index=m->texels[t*pitch+s];
  else { unsigned b=m->texels[t*pitch+(s>>1)]; index=(s&1u) ? b&15u : b>>4; }
  if(is_ramp(m)) {
   unsigned i8,a;
   if(m->format==B64_GPU_I4) { i8=index*17u; a=255; }
   else { unsigned i3=index>>1; i8=i3<<5|i3<<2|i3>>1; a=index&1u ? 255u : 0u; }
   for(k=0;k<3;++k) {
    int x=(int)expand5((lo>>(11-5*k))&31u),y=(int)expand5((hi>>(11-5*k))&31u);
    o[k]=(uint8_t)(x+(((y-x)*(int)i8+128)>>8));
   }
   o[3]=(uint8_t)a;
  } else {
   const uint8_t *p=edge && index==255u ? edge : m->tlut+2u*index; unsigned c=(unsigned)p[0]<<8|p[1];
   for(k=0;k<3;++k)o[k]=(uint8_t)expand5((c>>(11-5*k))&31u);
   o[3]=c&1u ? 255 : 0;
  }
 }
}
static GLuint texture_of(const b64_gpu_material_t *m)
{
 /* Keyed by addresses and contents: one address may show several pieces
  * in turn (a staging buffer), each kept. */
 const uint8_t *edge=edge_of(m); uint32_t h=content(m,edge);
 uintptr_t key=(uintptr_t)m->texels^(uintptr_t)m->tlut*31u^(uintptr_t)edge*17u^(uintptr_t)m->width<<20^(uintptr_t)m->rows<<8^m->format^h;
 unsigned base=(unsigned)((key*2654435761u)>>12)&(TEX_SLOTS-1u)&~(TEX_WAYS-1u),i,victim=base;
 tex_t *e;
 for(i=base;i<base+TEX_WAYS;++i) {
  tex_t *x=&texes[i];
  if(x->used && x->texels==m->texels && x->tlut==m->tlut && x->edge==edge && x->width==m->width && x->rows==m->rows &&
     x->format==m->format && x->hash==h) { x->frame=frame_number; return x->tex; }
  if(!x->used || (texes[victim].used && x->frame<texes[victim].frame))victim=i;
 }
 e=&texes[victim];
 if(!e->tex)gl.GenTextures(1,&e->tex);
 e->texels=m->texels; e->tlut=m->tlut; e->edge=edge; e->width=m->width; e->rows=m->rows; e->format=m->format; e->used=1;
 e->hash=h; e->frame=frame_number;
 decode(m,edge);
 /* The batch may still draw this texture's old picture. */
 flush();
 gl.BindTexture(GL_TEXTURE_2D,e->tex);
 gl.TexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,m->width,m->rows,0,GL_RGBA,GL_UNSIGNED_BYTE,rgba);
 if(have_state)gl.BindTexture(GL_TEXTURE_2D,cur.tex);
 return e->tex;
}

/* ---- batches ---- */
static void flush(void)
{
 if(!batched)return;
 if(streamed+batched>STREAM) {
  gl.BufferData(GL_ARRAY_BUFFER,(GLsizeiptr)(STREAM*sizeof(vtx_t)),NULL,GL_STREAM_DRAW); streamed=0;
 }
 gl.BufferSubData(GL_ARRAY_BUFFER,(GLintptr)(streamed*sizeof(vtx_t)),(GLsizeiptr)(batched*sizeof(vtx_t)),batch);
 gl.DrawArrays(GL_TRIANGLES,(GLint)streamed,(GLsizei)batched);
 streamed+=batched; batched=0;
}
static void apply(const state_t *s)
{
 if(have_state && !memcmp(s,&cur,sizeof(cur)))return;
 flush();
 if(!have_state || s->tex!=cur.tex)gl.BindTexture(GL_TEXTURE_2D,s->tex);
 if(!have_state || s->sampler!=cur.sampler)gl.BindSampler(0,samplers[s->sampler]);
 if(!have_state || s->depth!=cur.depth) {
  if(s->depth==DEPTH_NONE)gl.Disable(GL_DEPTH_TEST); else gl.Enable(GL_DEPTH_TEST);
  gl.DepthMask(s->depth==DEPTH_WRITE ? GL_TRUE : GL_FALSE);
 }
 if(!have_state || s->blend!=cur.blend) {
  if(!s->blend)gl.Disable(GL_BLEND);
  else { gl.Enable(GL_BLEND); gl.BlendColor(0,0,0,(float)s->blend/255.0f); }
 }
 if(!have_state || s->cut!=cur.cut)gl.Uniform1f(u_cut,s->cut ? 0.5f : -1.0f);
 if(!have_state || memcmp(s->flat,cur.flat,sizeof(cur.flat)))gl.Uniform4f(u_flat,s->flat[0],s->flat[1],s->flat[2],s->flat[3]);
 cur=*s; have_state=1;
}
static vtx_t *room(unsigned n)
{
 vtx_t *v;
 if(batched+n>BATCH)flush();
 v=batch+batched; batched+=n;
 return v;
}
/* The scissor in the picture's pixels (GL rows count from the bottom). */
static void scissor_set(int left,int top,int right,int bottom)
{
 int x0=left*pic_w/W,x1=right*pic_w/W,y0=top*pic_h/H,y1=bottom*pic_h/H;
 if(target>=0) {
  x0=left*B64_GPU_TARGET/W; x1=(right*B64_GPU_TARGET+W-1)/W;
  y0=top*B64_GPU_TARGET/H; y1=(bottom*B64_GPU_TARGET+H-1)/H;
  gl.Scissor(x0,B64_GPU_TARGET-y1,x1-x0,y1-y0);
  return;
 }
 gl.Scissor(x0,pic_h-y1,x1-x0,y1-y0);
}
static void colour5551(uint16_t c,float out[4])
{
 out[0]=(float)expand5(c>>11&31u)/255.0f; out[1]=(float)expand5(c>>6&31u)/255.0f; out[2]=(float)expand5(c>>1&31u)/255.0f; out[3]=1.0f;
}

void b64_gpu_init(void) { }
void b64_gpu_frame_begin(const b64_gpu_view_t *v)
{
 float c[4];
 if(in_frame)sys_error("gpu: frame already begun");
 view=*v; in_frame=1; memset(&counts,0,sizeof(counts));
 vp_shift=-1; frame_horizon_q8=v->horizon_q8;
 clip_left=0; clip_top=0; clip_right=W; clip_bottom=H;
 loaded_texels=loaded_tlut=loaded_edge=NULL; memset(&material,0,sizeof(material));
 ++frame_number; have_state=0; batched=0;
 target=-1;
 gl.BindFramebuffer(GL_FRAMEBUFFER,fbo); gl.Viewport(0,0,pic_w,pic_h);
 gl.BindVertexArray(vao); gl.BindBuffer(GL_ARRAY_BUFFER,vbo); gl.UseProgram(program);
 gl.BufferData(GL_ARRAY_BUFFER,(GLsizeiptr)(STREAM*sizeof(vtx_t)),NULL,GL_STREAM_DRAW); streamed=0;
 gl.DepthFunc(GL_LESS); gl.BlendFunc(GL_CONSTANT_ALPHA,GL_ONE_MINUS_CONSTANT_ALPHA);
 gl.Disable(GL_SCISSOR_TEST); gl.DepthMask(GL_TRUE);
 colour5551(v->clear,c); gl.ClearColor(c[0],c[1],c[2],1.0f);
 gl.Clear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
 gl.Enable(GL_SCISSOR_TEST); scissor_set(0,0,W,H);
}
/* The host's counts (plat/host/gpu.c), the same checks. */
void b64_gpu_material(const b64_gpu_material_t *m)
{
 const uint8_t *edge=edge_of(m);
 if(!in_frame)sys_error("gpu: material outside a frame");
 material=*m; ++counts.materials;
 if(m->texels && m->texels!=loaded_texels) {
  unsigned pitch=pitch_of(m);
  if(pitch*m->rows>(is_ramp(m) || m->format==B64_GPU_RGBA16 ? 4096u : 2048u) || !m->rows)
   sys_error("gpu: piece of %ux%u exceeds TMEM",m->width,m->rows);
  loaded_texels=m->texels; ++counts.texture_uploads; counts.upload_bytes+=pitch*m->rows;
 }
 if(m->format==B64_GPU_RGBA16) {
  /* a target's picture: its texture, from the piece's row on */
  unsigned k;
  for(k=0;k<TARGETS;++k)
   if(targets[k].pixels && (const uint8_t *)m->texels>=(const uint8_t *)targets[k].pixels &&
      (const uint8_t *)m->texels<(const uint8_t *)targets[k].pixels+B64_GPU_TARGET_BYTES)break;
  if(k==TARGETS)sys_error("gpu: RGBA16 material outside every target");
  material_rows=(unsigned)(((const uint8_t *)m->texels-(const uint8_t *)targets[k].pixels)/(2u*B64_GPU_TARGET));
  material_tex=targets[k].tex;
  return;
 }
 if(m->texels && !is_ramp(m) && (m->tlut!=loaded_tlut || (loaded_edge && !edge))) {
  loaded_tlut=m->tlut; loaded_edge=NULL; ++counts.palette_uploads;
 }
 if(m->texels && edge && edge!=loaded_edge) { loaded_edge=edge; ++counts.palette_uploads; }
 material_tex=m->texels ? texture_of(m) : white;
}
/* The draw state of the current material; `rect`: the 2D layer's. */
static void material_state(int rect)
{
 state_t s; unsigned f=material.flags;
 memset(&s,0,sizeof(s));
 if(material.texels) {
  s.tex=material_tex; s.flat[0]=s.flat[1]=s.flat[2]=s.flat[3]=1.0f;
  if(!rect)s.sampler=(uint8_t)((f&B64_GPU_FILTER ? 1u : 0u)|(f&B64_GPU_WRAP_S ? 2u : 0u)|(f&B64_GPU_WRAP_T ? 4u : 0u));
 } else { s.tex=white; colour5551(material.flat,s.flat); }
 s.cut=(uint8_t)(material.texels && (f&B64_GPU_CUTOUT));
 s.blend=f&B64_GPU_BLEND33 ? 85u : f&B64_GPU_BLEND66 ? 170u : 0u;
 s.depth=(uint8_t)(rect || (f&B64_GPU_NO_DEPTH) ? DEPTH_NONE : s.blend ? DEPTH_TEST : DEPTH_WRITE);
 apply(&s);
}
void b64_gpu_poly(const b64_gpu_vertex_t *in,unsigned count)
{
 vtx_t p[B64_GPU_POLY_MAX],*o; unsigned i;
 double su,sv,m=material.flags&B64_GPU_DECAL ? 128.0/127.0 : 1.0;
 if(!in_frame || count<3 || count>B64_GPU_POLY_MAX)sys_error("gpu: polygon of %u vertices",count);
 material_state(0);
 su=material.texels ? 1.0/(32.0*material.width) : 0.0; sv=material.texels ? 1.0/(32.0*material.rows) : 0.0;
 if(material.texels && material.format==B64_GPU_RGBA16)sv=1.0/(32.0*B64_GPU_TARGET);
 for(i=0;i<count;++i) {
  double right=in[i].side/16.0,ahead=in[i].depth/16.0,up=in[i].up/16.0,x,y;
  if(vp_shift>=0) {
   right=((in[i].side>>vp_shift)+(int32_t)(((int64_t)(uint32_t)in[i].depth*vp_kx)/160))/16.0;
   up=(in[i].up>>vp_shift)/16.0;
  }
  if(ahead<B64_GPU_NEAR*0.5)sys_error("gpu: vertex %u at depth %ld",i,(long)ahead);
  x=W/2+B64_GPU_FOCAL_X*right/ahead;
  y=view.horizon_q8/256.0-(B64_GPU_FOCAL_Y_Q8/256.0)*up/ahead;
  if(target>=0) { x/=5.0; y=y*4.0/15.0; x=x*W/B64_GPU_TARGET; y=y*H/B64_GPU_TARGET; }
  /* Clip space with w = depth: window depth 1 - 2m/depth, linear in 1/depth. */
  p[i].x=(float)((x/(W/2)-1.0)*ahead); p[i].y=(float)((1.0-y/(H/2))*ahead);
  p[i].z=(float)(ahead-4.0*m); p[i].w=(float)ahead;
  p[i].u=(float)(in[i].s*su); p[i].v=(float)(in[i].t*sv);
  if(material.texels && material.format==B64_GPU_RGBA16)   /* the target texture's rows run bottom up */
   p[i].v=(float)(1.0-(in[i].t/32.0+material_rows)/B64_GPU_TARGET);
  p[i].r=in[i].r; p[i].g=in[i].g; p[i].b=in[i].b; p[i].a=255;
 }
 o=room(3u*(count-2u));
 for(i=1;i+1<count;++i) { *o++=p[0]; *o++=p[i]; *o++=p[i+1]; }
 ++counts.polygons; counts.triangles+=count-2; counts.vertices+=count;
 counts.command_bytes+=20u*(count-2)+16u*count;
}
void b64_gpu_scissor(int left,int top,int right,int bottom)
{
 if(!in_frame || left<0 || top<0 || right>W || bottom>H || left>right || top>bottom)
  sys_error("gpu: scissor %d %d %d %d",left,top,right,bottom);
 if(left==clip_left && top==clip_top && right==clip_right && bottom==clip_bottom)return;
 flush();
 clip_left=left; clip_top=top; clip_right=right; clip_bottom=bottom;
 scissor_set(left,top,right,bottom);
}
void b64_gpu_viewport(int x0,int y0,int shift,int32_t horizon_q8)
{
 if(!in_frame || target>=0 || shift>1 || x0<0 || y0<0 || x0>=W || y0>=H)sys_error("gpu: viewport %d %d %d",x0,y0,shift);
 if(shift<0) { vp_shift=-1; view.horizon_q8=frame_horizon_q8; return; }
 vp_shift=shift; vp_kx=x0+(160>>shift)-160;
 view.horizon_q8=y0*256+(horizon_q8>>shift);
}
/* A screen-space quad (pixels of the 320x240 screen) with s, t (texels of
 * the piece) at its corners. */
static void quad(double x0,double y0,double x1,double y1,double s0,double t0,double s1,double t1,const uint8_t rgb[3])
{
 vtx_t c[4],*o; unsigned k;
 double xs[4]={x0,x1,x1,x0},ys[4]={y0,y0,y1,y1},ss[4]={s0,s1,s1,s0},ts[4]={t0,t0,t1,t1};
 for(k=0;k<4;++k) {
  c[k].x=(float)(xs[k]/(W/2)-1.0); c[k].y=(float)(1.0-ys[k]/(H/2)); c[k].z=0.0f; c[k].w=1.0f;
  c[k].u=(float)ss[k]; c[k].v=(float)ts[k]; c[k].r=rgb[0]; c[k].g=rgb[1]; c[k].b=rgb[2]; c[k].a=255;
 }
 o=room(6);
 o[0]=c[0]; o[1]=c[1]; o[2]=c[2]; o[3]=c[0]; o[4]=c[2]; o[5]=c[3];
}
/* TEXTURE_RECTANGLE: pixel x of the rectangle takes texel floor((32 s + (x
 * - x0) dsdx) / 1024); the quad's s is that at each pixel's centre, plus
 * half a 1/1024 step so that GL's nearest texel is the floor. */
void b64_gpu_rects(const b64_gpu_material_t *m,const b64_gpu_rect_t *r,unsigned count)
{
 unsigned i;
 if(!in_frame || !m->texels || (m->format!=B64_GPU_CI8 && m->format!=B64_GPU_CI4) ||
    (m->flags&~(B64_GPU_CUTOUT|B64_GPU_BLEND33|B64_GPU_BLEND66|B64_GPU_NO_DEPTH)))
  sys_error("gpu: rectangles of format %u flags %u",m->format,m->flags);
 if(!count)return;
 b64_gpu_material(m);
 material.flags|=B64_GPU_NO_DEPTH;
 material_state(1);
 for(i=0;i<count;++i,++r) {
  double s0,s1,t0,t1,w=(double)material.width*1024.0,h=(double)material.rows*1024.0; uint8_t rgb[3];
  if(r->x0<0 || r->y0<0 || r->x1>W || r->y1>H || r->x0>=r->x1 || r->y0>=r->y1)
   sys_error("gpu: rectangle %d %d %d %d",r->x0,r->y0,r->x1,r->y1);
  s0=(32.0*r->s-0.5*r->dsdx+0.5)/w; s1=(32.0*r->s+(r->x1-r->x0-0.5)*r->dsdx+0.5)/w;
  t0=(32.0*r->t-0.5*r->dtdy+0.5)/h; t1=(32.0*r->t+(r->y1-r->y0-0.5)*r->dtdy+0.5)/h;
  rgb[0]=r->r; rgb[1]=r->g; rgb[2]=r->b;
  quad(r->x0,r->y0,r->x1,r->y1,s0,t0,s1,t1,rgb);
 }
 counts.command_bytes+=16u*count;
}
void b64_gpu_clear_depth(void)
{
 if(!in_frame)sys_error("gpu: depth clear outside a frame");
 flush();
 gl.Disable(GL_SCISSOR_TEST); gl.DepthMask(GL_TRUE);
 gl.Clear(GL_DEPTH_BUFFER_BIT);
 gl.Enable(GL_SCISSOR_TEST);
 if(have_state)gl.DepthMask(cur.depth==DEPTH_WRITE ? GL_TRUE : GL_FALSE);
}
#if B64_TILE_VIEWS
/* The target drawn into its own frame buffer at B64_GPU_TARGET square (the
 * view scaled as the cart's: column / 5, row * 4 / 15). */
void b64_gpu_target(uint16_t *pixels,int32_t horizon_q8)
{
 unsigned k;
 if(!in_frame || vp_shift>=0 || !pixels==(target<0))sys_error("gpu: target %p",(void *)pixels);
 flush();
 if(!pixels) {
  target=-1; view.horizon_q8=frame_horizon_q8;
  gl.BindFramebuffer(GL_FRAMEBUFFER,fbo); gl.Viewport(0,0,pic_w,pic_h);
  clip_left=0; clip_top=0; clip_right=W; clip_bottom=H; scissor_set(0,0,W,H);
  gl.Disable(GL_SCISSOR_TEST); gl.DepthMask(GL_TRUE); gl.Clear(GL_DEPTH_BUFFER_BIT); gl.Enable(GL_SCISSOR_TEST);
  have_state=0;
  return;
 }
 for(k=0;k<TARGETS && targets[k].pixels!=pixels;++k) {}
 if(k==TARGETS) {
  for(k=0;k<TARGETS && targets[k].pixels;++k) {}
  if(k==TARGETS)sys_error("gpu: more than %d targets",TARGETS);
  targets[k].pixels=pixels;
  gl.GenTextures(1,&targets[k].tex); gl.BindTexture(GL_TEXTURE_2D,targets[k].tex);
  gl.TexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,B64_GPU_TARGET,B64_GPU_TARGET,0,GL_RGBA,GL_UNSIGNED_BYTE,NULL);
  gl.GenRenderbuffers(1,&targets[k].depth); gl.BindRenderbuffer(GL_RENDERBUFFER,targets[k].depth);
  gl.RenderbufferStorage(GL_RENDERBUFFER,GL_DEPTH_COMPONENT24,B64_GPU_TARGET,B64_GPU_TARGET);
  gl.GenFramebuffers(1,&targets[k].fbo); gl.BindFramebuffer(GL_FRAMEBUFFER,targets[k].fbo);
  gl.FramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,targets[k].tex,0);
  gl.FramebufferRenderbuffer(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_RENDERBUFFER,targets[k].depth);
  if(gl.CheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE)gl_fatal("target frame buffer incomplete");
 }
 target=(int)k; view.horizon_q8=horizon_q8;
 gl.BindFramebuffer(GL_FRAMEBUFFER,targets[k].fbo); gl.Viewport(0,0,B64_GPU_TARGET,B64_GPU_TARGET);
 gl.Disable(GL_SCISSOR_TEST); gl.DepthMask(GL_TRUE); gl.ClearColor(0,0,0,1);
 gl.Clear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
 gl.Enable(GL_SCISSOR_TEST);
 clip_left=0; clip_top=0; clip_right=W; clip_bottom=H; scissor_set(0,0,W,H);
 have_state=0;
}
#endif
/* out = frame + a / 255 (C - frame) over the rectangle, whatever the scissor. */
void b64_gpu_tint(const uint8_t rgba[4],int left,int top,int right,int bottom)
{
 static const uint8_t full[3]={255,255,255};
 state_t s; unsigned k;
 if(!in_frame)sys_error("gpu: tint outside a frame");
 if(target>=0)sys_error("gpu: tint into a target");
 if(left<0 || top<0 || right>W || bottom>H || left>=right || top>=bottom)sys_error("gpu: tint %d %d %d %d",left,top,right,bottom);
 if(!rgba[3])return;
 ++counts.tints; counts.command_bytes+=32u;
 memset(&s,0,sizeof(s));
 s.tex=white; s.depth=DEPTH_NONE; s.blend=rgba[3];
 /* the vertex colour 255 is 255/256 in the shader */
 for(k=0;k<3;++k)s.flat[k]=(float)rgba[k]/255.0f*256.0f/255.0f;
 s.flat[3]=1.0f;
 apply(&s);
 gl.Disable(GL_SCISSOR_TEST);
 quad(left,top,right,bottom,0,0,1,1,full);
 flush();
 gl.Enable(GL_SCISSOR_TEST);
 /* the next material sets its state again */
 have_state=0;
}
void b64_gpu_frame_end(b64_gpu_counts_t *out)
{
 if(!in_frame)sys_error("gpu: frame end without begin");
 if(target>=0)sys_error("gpu: frame end inside a target");
 flush();
 in_frame=0; vp_shift=-1; shown=1;
 pc_present();
 if(out)*out=counts;
}
int b64_gpu_in_frame(void) { return in_frame; }
void b64_gpu_finish(void) { }
int b64_gpu_rows2d(void) { return B64_HEIGHT; }

/* ---- the picture ---- */
/* A picture the engine drew in software (the boot card): into the frame
 * buffer, nearest, as the picture of the frame. */
void sys_present(const uint16_t *pixels)
{
 static const uint8_t full[3]={255,255,255};
 state_t s;
 if(in_frame)sys_error("gl: software picture inside a frame");
 gl.BindFramebuffer(GL_FRAMEBUFFER,fbo); gl.Viewport(0,0,pic_w,pic_h);
 gl.BindVertexArray(vao); gl.BindBuffer(GL_ARRAY_BUFFER,vbo); gl.UseProgram(program);
 gl.Disable(GL_SCISSOR_TEST);
 gl.BindTexture(GL_TEXTURE_2D,soft);
 gl.TexImage2D(GL_TEXTURE_2D,0,GL_RGBA,W,H,0,GL_RGBA,GL_UNSIGNED_SHORT_5_5_5_1,pixels);
 have_state=0; batched=0; streamed=0;
 gl.BufferData(GL_ARRAY_BUFFER,(GLsizeiptr)(STREAM*sizeof(vtx_t)),NULL,GL_STREAM_DRAW);
 memset(&s,0,sizeof(s)); s.tex=soft; s.depth=DEPTH_NONE;
 s.flat[0]=s.flat[1]=s.flat[2]=256.0f/255.0f; s.flat[3]=1.0f;
 apply(&s);
 quad(0,0,W,H,0,0,1,1,full);
 flush(); have_state=0; shown=1;
 pc_present();
}
/* SCREEN EDGE X and Y (engine/core/sys.h sys_display_set): the 4:3
 * picture edge_x/60 of its width smaller on the left and the right,
 * edge_y/60 of its height at the top and the bottom (a television's
 * overscan); one screen mode. */
static unsigned present_x,present_y;
void sys_display_set(unsigned mode,unsigned edge_x,unsigned edge_y) { (void)mode; present_x=edge_x; present_y=edge_y; }
void pc_present(void)
{
 int dw,dh,x0,y0,w,h;
 SDL_GL_GetDrawableSize(pc_window,&dw,&dh);
 /* 4:3 inside the window */
 if(dw*3>=dh*4) { h=dh; w=dh*4/3; } else { w=dw; h=dw*3/4; }
 w-=2*(w*(int)present_x/60); h-=2*(h*(int)present_y/60);
 x0=(dw-w)/2; y0=(dh-h)/2;
 gl.Disable(GL_SCISSOR_TEST);
 gl.BindFramebuffer(GL_READ_FRAMEBUFFER,fbo); gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER,0);
 gl.Viewport(0,0,dw,dh); gl.ClearColor(0,0,0,1); gl.Clear(GL_COLOR_BUFFER_BIT);
 gl.BlitFramebuffer(0,0,pic_w,pic_h,x0,y0,x0+w,y0+h,GL_COLOR_BUFFER_BIT,pc_options.present_linear ? GL_LINEAR : GL_NEAREST);
 if(pc_options.finish)gl.Finish();
 SDL_GL_SwapWindow(pc_window);
 gl.BindFramebuffer(GL_FRAMEBUFFER,fbo);
}
/* The last picture at its own size as a PPM (P6). */
int sys_shot(const char *path)
{
 static uint8_t px[8192u*4u];
 FILE *f; int y,failed=0;
 if(!shown)return 1;
 if(!path)return 1;
 f=fopen(path,"wb");
 if(!f)return -1;
 gl.BindFramebuffer(GL_READ_FRAMEBUFFER,fbo);
 if(fprintf(f,"P6\n%d %d\n255\n",pic_w,pic_h)<0)failed=1;
 for(y=pic_h-1;y>=0;--y) {
  int x;
  gl.ReadPixels(0,y,pic_w,1,GL_RGBA,GL_UNSIGNED_BYTE,px);
  for(x=0;x<pic_w;++x) { px[3*x]=px[4*x]; px[3*x+1]=px[4*x+1]; px[3*x+2]=px[4*x+2]; }
  if(fwrite(px,3,(size_t)pic_w,f)!=(size_t)pic_w)failed=1;
 }
 gl.BindFramebuffer(GL_FRAMEBUFFER,fbo);
 if(fclose(f))failed=1;
 return failed ? -1 : 0;
}
