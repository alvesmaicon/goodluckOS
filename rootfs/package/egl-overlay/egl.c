// The libEGL apps load. Every EGL call goes to the GPU driver's own (libEGL-driver.so.1: Mesa's libEGL, or ARM's
// libMali.so from /usr/lib/mali, which appd puts first in LD_LIBRARY_PATH): this library only defines what it needs to
// see. eglSwapBuffers first draws the overlay (hud.c) over the frame, as part of it, in the app's own GLES 2/3 context,
// putting back every piece of GL state it touches; a GLES 1 app gets it from a GLES2 context of its own.
#define _GNU_SOURCE
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <dlfcn.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "font.h"
#include "overlay.h"

// only what this library defines is exported: the rest of the driver's EGL is found behind it
#define EXPORT __attribute__((visibility("default")))
#define MAX_QUADS 512
#define MAX_CONTEXTS 8
#define FONT_W 128
#define FONT_H 256
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))

// GLES 3 and OES_vertex_array_object state, by value: gl2.h has none of it
#define OV_VERTEX_ARRAY_BINDING 0x85B5
#define OV_SAMPLER_BINDING 0x8919
#define OV_RASTERIZER_DISCARD 0x8C89
#define OV_READ_FRAMEBUFFER 0x8CA8
#define OV_DRAW_FRAMEBUFFER 0x8CA9
#define OV_READ_FRAMEBUFFER_BINDING 0x8CAA
#define OV_VERTEX_ATTRIB_ARRAY_DIVISOR 0x88FE
#define OV_VERTEX_ATTRIB_ARRAY_INTEGER 0x88FD
#define OV_PIXEL_UNPACK_BUFFER 0x88EC
#define OV_PIXEL_UNPACK_BUFFER_BINDING 0x88EF
#define OV_UNPACK_ROW_LENGTH 0x0CF2
#define OV_UNPACK_SKIP_ROWS 0x0CF3
#define OV_UNPACK_SKIP_PIXELS 0x0CF4

typedef void (*proc)(void);
typedef EGLBoolean (*swap_damage_fn)(EGLDisplay, EGLSurface, const EGLint *, EGLint);

static struct {
   EGLBoolean (*SwapBuffers)(EGLDisplay, EGLSurface);
   swap_damage_fn SwapBuffersWithDamageKHR, SwapBuffersWithDamageEXT;
   proc (*GetProcAddress)(const char *);
   EGLBoolean (*Terminate)(EGLDisplay);
   EGLBoolean (*DestroyContext)(EGLDisplay, EGLContext);
   EGLContext (*GetCurrentContext)(void);
   EGLSurface (*GetCurrentSurface)(EGLint);
   EGLBoolean (*MakeCurrent)(EGLDisplay, EGLSurface, EGLSurface, EGLContext);
   EGLContext (*CreateContext)(EGLDisplay, EGLConfig, EGLContext, const EGLint *);
   EGLBoolean (*QueryContext)(EGLDisplay, EGLContext, EGLint, EGLint *);
   EGLBoolean (*QuerySurface)(EGLDisplay, EGLSurface, EGLint, EGLint *);
   EGLBoolean (*ChooseConfig)(EGLDisplay, const EGLint *, EGLConfig *, EGLint, EGLint *);
   EGLenum (*QueryAPI)(void);
   EGLBoolean (*BindAPI)(EGLenum);
} egl;

static struct {
   PFNGLCREATESHADERPROC CreateShader;
   PFNGLSHADERSOURCEPROC ShaderSource;
   PFNGLCOMPILESHADERPROC CompileShader;
   PFNGLGETSHADERIVPROC GetShaderiv;
   PFNGLDELETESHADERPROC DeleteShader;
   PFNGLCREATEPROGRAMPROC CreateProgram;
   PFNGLATTACHSHADERPROC AttachShader;
   PFNGLBINDATTRIBLOCATIONPROC BindAttribLocation;
   PFNGLLINKPROGRAMPROC LinkProgram;
   PFNGLGETPROGRAMIVPROC GetProgramiv;
   PFNGLUSEPROGRAMPROC UseProgram;
   PFNGLGETUNIFORMLOCATIONPROC GetUniformLocation;
   PFNGLUNIFORM2FPROC Uniform2f;
   PFNGLGENTEXTURESPROC GenTextures;
   PFNGLBINDTEXTUREPROC BindTexture;
   PFNGLTEXPARAMETERIPROC TexParameteri;
   PFNGLTEXIMAGE2DPROC TexImage2D;
   PFNGLPIXELSTOREIPROC PixelStorei;
   PFNGLACTIVETEXTUREPROC ActiveTexture;
   PFNGLENABLEPROC Enable;
   PFNGLDISABLEPROC Disable;
   PFNGLISENABLEDPROC IsEnabled;
   PFNGLGETINTEGERVPROC GetIntegerv;
   PFNGLGETBOOLEANVPROC GetBooleanv;
   PFNGLGETFLOATVPROC GetFloatv;
   PFNGLGETSTRINGPROC GetString;
   PFNGLBLENDFUNCSEPARATEPROC BlendFuncSeparate;
   PFNGLBLENDEQUATIONSEPARATEPROC BlendEquationSeparate;
   PFNGLCOLORMASKPROC ColorMask;
   PFNGLVIEWPORTPROC Viewport;
   PFNGLSCISSORPROC Scissor;
   PFNGLBINDBUFFERPROC BindBuffer;
   PFNGLBINDFRAMEBUFFERPROC BindFramebuffer;
   PFNGLVERTEXATTRIBPOINTERPROC VertexAttribPointer;
   PFNGLENABLEVERTEXATTRIBARRAYPROC EnableVertexAttribArray;
   PFNGLDISABLEVERTEXATTRIBARRAYPROC DisableVertexAttribArray;
   PFNGLGETVERTEXATTRIBIVPROC GetVertexAttribiv;
   PFNGLGETVERTEXATTRIBPOINTERVPROC GetVertexAttribPointerv;
   PFNGLDRAWARRAYSPROC DrawArrays;
   PFNGLLINEWIDTHPROC LineWidth;
} gl;

static const char *gl_names[] = {
   "glCreateShader", "glShaderSource", "glCompileShader", "glGetShaderiv", "glDeleteShader", "glCreateProgram",
   "glAttachShader", "glBindAttribLocation", "glLinkProgram", "glGetProgramiv", "glUseProgram",
   "glGetUniformLocation", "glUniform2f", "glGenTextures", "glBindTexture", "glTexParameteri", "glTexImage2D",
   "glPixelStorei", "glActiveTexture", "glEnable", "glDisable", "glIsEnabled", "glGetIntegerv", "glGetBooleanv", "glGetFloatv",
   "glGetString", "glBlendFuncSeparate", "glBlendEquationSeparate", "glColorMask", "glViewport", "glScissor",
   "glBindBuffer", "glBindFramebuffer", "glVertexAttribPointer", "glEnableVertexAttribArray",
   "glDisableVertexAttribArray", "glGetVertexAttribiv", "glGetVertexAttribPointerv", "glDrawArrays", "glLineWidth",
};
_Static_assert(sizeof(gl) == ARRAY_SIZE(gl_names) * sizeof(void *), "gl and gl_names differ");

// GLES 3 (or an extension) only
static struct {
   void (*BindVertexArray)(GLuint);
   void (*BindVertexArrayOES)(GLuint);
   void (*BindSampler)(GLuint, GLuint);
   void (*VertexAttribDivisor)(GLuint, GLuint);
   void (*VertexAttribIPointer)(GLuint, GLint, GLenum, GLsizei, const void *);
   void (*Finish)(void);
} gl3;

// the overlay's program and font: in an app's context (app set), or in a context of the overlay's own for a GLES 1
// app's surface config (own set); failed: neither could be made, no overlay there
static struct context {
   EGLDisplay dpy;
   EGLContext app, own;
   EGLint config;
   bool failed, es3, vao;
   GLuint program, texture;
   GLint scale;
} contexts[MAX_CONTEXTS];

struct quad {
   float x1, y1, x2, y2, u1, v1, u2, v2, color[4];
};
static struct quad rects[MAX_QUADS], glyphs[MAX_QUADS], lines[MAX_QUADS];
static unsigned num_rects, num_glyphs, num_lines;

struct vertex {
   float x, y, u, v, color[4];
};

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_once_t once = PTHREAD_ONCE_INIT;
static bool loaded;

static void say(const char *what)
{
   fprintf(stderr, "egl-overlay: %s\n", what);
}

static void load(void)
{
   // already loaded: it is this library's dependency
   void *lib = dlopen("libEGL-driver.so.1", RTLD_NOW | RTLD_NOLOAD);

   if (!lib) {
      say("no libEGL-driver.so.1");
      return;
   }
   egl.SwapBuffers = dlsym(lib, "eglSwapBuffers");
   egl.GetProcAddress = dlsym(lib, "eglGetProcAddress");
   egl.Terminate = dlsym(lib, "eglTerminate");
   egl.DestroyContext = dlsym(lib, "eglDestroyContext");
   egl.GetCurrentContext = dlsym(lib, "eglGetCurrentContext");
   egl.GetCurrentSurface = dlsym(lib, "eglGetCurrentSurface");
   egl.MakeCurrent = dlsym(lib, "eglMakeCurrent");
   egl.CreateContext = dlsym(lib, "eglCreateContext");
   egl.QueryContext = dlsym(lib, "eglQueryContext");
   egl.QuerySurface = dlsym(lib, "eglQuerySurface");
   egl.ChooseConfig = dlsym(lib, "eglChooseConfig");
   egl.QueryAPI = dlsym(lib, "eglQueryAPI");
   egl.BindAPI = dlsym(lib, "eglBindAPI");
   if (!egl.SwapBuffers || !egl.GetProcAddress || !egl.Terminate || !egl.DestroyContext ||
       !egl.GetCurrentContext || !egl.GetCurrentSurface || !egl.MakeCurrent || !egl.CreateContext ||
       !egl.QueryContext || !egl.QuerySurface || !egl.ChooseConfig || !egl.QueryAPI || !egl.BindAPI) {
      say("the driver's EGL lacks a core function");
      return;
   }
   egl.SwapBuffersWithDamageKHR = (swap_damage_fn)egl.GetProcAddress("eglSwapBuffersWithDamageKHR");
   egl.SwapBuffersWithDamageEXT = (swap_damage_fn)egl.GetProcAddress("eglSwapBuffersWithDamageEXT");
   loaded = true;
}

static void *gl_proc(void *lib, const char *name)
{
   void *f = lib ? dlsym(lib, name) : NULL;

   return f ? f : (void *)egl.GetProcAddress(name);
}

static bool load_gl(void)
{
   static int state;   // 0 not tried, 1 ready, -1 failed
   void *lib;

   if (state)
      return state > 0;
   state = -1;
   // the driver's GLES2: Mesa's, or libMali.so through /usr/lib/mali's link
   lib = dlopen("libGLESv2.so.2", RTLD_NOW | RTLD_LOCAL);
   for (unsigned i = 0; i < ARRAY_SIZE(gl_names); i++) {
      void *f = gl_proc(lib, gl_names[i]);
      if (!f) {
         say("the driver's GLES2 lacks a function");
         return false;
      }
      memcpy((char *)&gl + i * sizeof(void *), &f, sizeof(void *));
   }
   gl3.BindVertexArray = gl_proc(lib, "glBindVertexArray");
   gl3.BindVertexArrayOES = gl_proc(lib, "glBindVertexArrayOES");
   gl3.BindSampler = gl_proc(lib, "glBindSampler");
   gl3.VertexAttribDivisor = gl_proc(lib, "glVertexAttribDivisor");
   gl3.VertexAttribIPointer = gl_proc(lib, "glVertexAttribIPointer");
   gl3.Finish = gl_proc(lib, "glFinish");
   state = 1;
   return true;
}

static int64_t now_ms(void)
{
   struct timespec t;

   clock_gettime(CLOCK_MONOTONIC, &t);
   return t.tv_sec * 1000LL + t.tv_nsec / 1000000;
}

void ov_rect(unsigned x1, unsigned y1, unsigned x2, unsigned y2, const float *color)
{
   if (num_rects == MAX_QUADS)
      return;
   rects[num_rects++] = (struct quad){x1, y1, x2, y2, -1, -1, -1, -1, {color[0], color[1], color[2], color[3]}};
}

void ov_glyph(unsigned x1, unsigned y1, unsigned x2, unsigned y2, unsigned char c, const float *color)
{
   float u = (c % 16) * GLYPH_W, v = (c / 16) * GLYPH_H;

   if (num_glyphs == MAX_QUADS)
      return;
   glyphs[num_glyphs++] = (struct quad){x1, y1, x2, y2, u / FONT_W, v / FONT_H, (u + GLYPH_W) / FONT_W,
                                        (v + GLYPH_H) / FONT_H, {color[0], color[1], color[2], 1}};
}

void ov_line(float x1, float y1, float x2, float y2, const float *color)
{
   if (num_lines == MAX_QUADS)
      return;
   lines[num_lines++] = (struct quad){x1, y1, x2, y2, -1, -1, -1, -1, {color[0], color[1], color[2], color[3]}};
}

static GLuint shader(GLenum type, const char *src)
{
   GLuint s = gl.CreateShader(type);
   GLint ok = 0;

   gl.ShaderSource(s, 1, &src, NULL);
   gl.CompileShader(s);
   gl.GetShaderiv(s, GL_COMPILE_STATUS, &ok);
   if (!ok) {
      gl.DeleteShader(s);
      return 0;
   }
   return s;
}

// the program and the font in the current context, leaving the context's texture and unpack state as they were
static bool make_objects(struct context *c)
{
   static const char *vs =
      "attribute vec2 pos;\n"
      "attribute vec2 uv;\n"
      "attribute vec4 color;\n"
      "uniform vec2 scale;\n"
      "varying vec2 v_uv;\n"
      "varying vec4 v_color;\n"
      "void main() {\n"
      "   gl_Position = vec4(pos * scale + vec2(-1.0, 1.0), 0.0, 1.0);\n"
      "   v_uv = uv;\n"
      "   v_color = color;\n"
      "}\n";
   // text: the glyph's coverage times its colour, as the Gallium HUD drew it; rectangles have no texture (u < 0)
   static const char *fs =
      "precision mediump float;\n"
      "uniform sampler2D font;\n"
      "varying vec2 v_uv;\n"
      "varying vec4 v_color;\n"
      "void main() {\n"
      "   gl_FragColor = v_uv.x < 0.0 ? v_color : v_color * texture2D(font, v_uv).r;\n"
      "}\n";
   static unsigned char pixels[FONT_W * FONT_H];
   static bool drawn;
   GLint ok = 0, active, bound, align, unpack[4] = {0};
   GLuint v, f, p;

   v = shader(GL_VERTEX_SHADER, vs);
   f = shader(GL_FRAGMENT_SHADER, fs);
   if (!v || !f) {
      say("shader didn't compile");
      return false;
   }
   p = gl.CreateProgram();
   gl.AttachShader(p, v);
   gl.AttachShader(p, f);
   gl.BindAttribLocation(p, 0, "pos");
   gl.BindAttribLocation(p, 1, "uv");
   gl.BindAttribLocation(p, 2, "color");
   gl.LinkProgram(p);
   gl.DeleteShader(v);
   gl.DeleteShader(f);
   gl.GetProgramiv(p, GL_LINK_STATUS, &ok);
   if (!ok) {
      say("program didn't link");
      return false;
   }
   c->program = p;
   c->scale = gl.GetUniformLocation(p, "scale");

   // the 256 glyphs in a 16x16 grid, as Mesa's util_font lays them out
   if (!drawn) {
      drawn = true;
      for (unsigned ch = 0; ch < 256; ch++)
         for (unsigned row = 0; row < GLYPH_H; row++)
            for (unsigned i = 0; i < GLYPH_W; i++)
               pixels[((ch / 16) * GLYPH_H + row) * FONT_W + (ch % 16) * GLYPH_W + i] =
                  font_8x14[ch][row] & (0x80 >> i) ? 0xff : 0;
   }
   gl.GetIntegerv(GL_ACTIVE_TEXTURE, &active);
   gl.ActiveTexture(GL_TEXTURE0);
   gl.GetIntegerv(GL_TEXTURE_BINDING_2D, &bound);
   gl.GetIntegerv(GL_UNPACK_ALIGNMENT, &align);
   if (c->es3) {
      const GLenum names[] = {OV_PIXEL_UNPACK_BUFFER_BINDING, OV_UNPACK_ROW_LENGTH, OV_UNPACK_SKIP_ROWS,
                              OV_UNPACK_SKIP_PIXELS};
      for (unsigned i = 0; i < 4; i++)
         gl.GetIntegerv(names[i], &unpack[i]);
      gl.BindBuffer(OV_PIXEL_UNPACK_BUFFER, 0);
      for (unsigned i = 1; i < 4; i++)
         gl.PixelStorei(names[i], 0);
   }
   gl.GenTextures(1, &c->texture);
   gl.BindTexture(GL_TEXTURE_2D, c->texture);
   gl.PixelStorei(GL_UNPACK_ALIGNMENT, 1);
   gl.TexImage2D(GL_TEXTURE_2D, 0, GL_LUMINANCE, FONT_W, FONT_H, 0, GL_LUMINANCE, GL_UNSIGNED_BYTE, pixels);
   gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
   gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
   gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
   gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
   gl.PixelStorei(GL_UNPACK_ALIGNMENT, align);
   if (c->es3) {
      gl.BindBuffer(OV_PIXEL_UNPACK_BUFFER, unpack[0]);
      gl.PixelStorei(OV_UNPACK_ROW_LENGTH, unpack[1]);
      gl.PixelStorei(OV_UNPACK_SKIP_ROWS, unpack[2]);
      gl.PixelStorei(OV_UNPACK_SKIP_PIXELS, unpack[3]);
   }
   gl.BindTexture(GL_TEXTURE_2D, bound);
   gl.ActiveTexture(active);
   return true;
}

// what drawing the overlay changes, as the app left it
static const GLenum caps[] = {
   GL_BLEND, GL_SCISSOR_TEST, GL_DEPTH_TEST, GL_STENCIL_TEST, GL_CULL_FACE, GL_POLYGON_OFFSET_FILL,
   GL_SAMPLE_ALPHA_TO_COVERAGE, GL_SAMPLE_COVERAGE, OV_RASTERIZER_DISCARD,
};

struct state {
   GLint program, array_buffer, active_texture, texture, draw_fb, read_fb, vao, sampler;
   GLint viewport[4], scissor[4], blend[6];
   GLfloat line_width;
   GLboolean color_mask[4], enabled[ARRAY_SIZE(caps)];
   struct {
      GLint on, size, type, normalized, stride, buffer, divisor, integer;
      void *pointer;
   } attr[3];
};

static const GLenum blend_names[] = {
   GL_BLEND_SRC_RGB, GL_BLEND_DST_RGB, GL_BLEND_SRC_ALPHA, GL_BLEND_DST_ALPHA, GL_BLEND_EQUATION_RGB,
   GL_BLEND_EQUATION_ALPHA,
};

static void save(struct context *c, struct state *s)
{
   unsigned ncaps = ARRAY_SIZE(caps) - !c->es3;

   memset(s, 0, sizeof(*s));
   gl.GetIntegerv(GL_CURRENT_PROGRAM, &s->program);
   gl.GetIntegerv(GL_ARRAY_BUFFER_BINDING, &s->array_buffer);
   gl.GetIntegerv(GL_ACTIVE_TEXTURE, &s->active_texture);
   gl.GetIntegerv(GL_FRAMEBUFFER_BINDING, &s->draw_fb);
   if (c->es3)
      gl.GetIntegerv(OV_READ_FRAMEBUFFER_BINDING, &s->read_fb);
   if (c->vao)
      gl.GetIntegerv(OV_VERTEX_ARRAY_BINDING, &s->vao);
   gl.GetIntegerv(GL_VIEWPORT, s->viewport);
   gl.GetIntegerv(GL_SCISSOR_BOX, s->scissor);
   for (unsigned i = 0; i < ARRAY_SIZE(blend_names); i++)
      gl.GetIntegerv(blend_names[i], &s->blend[i]);
   gl.GetBooleanv(GL_COLOR_WRITEMASK, s->color_mask);
   if (num_lines)
      gl.GetFloatv(GL_LINE_WIDTH, &s->line_width);
   for (unsigned i = 0; i < ncaps; i++)
      s->enabled[i] = gl.IsEnabled(caps[i]);
}

static void bind_vao(struct context *c, GLuint vao)
{
   if (c->es3 && gl3.BindVertexArray)
      gl3.BindVertexArray(vao);
   else if (gl3.BindVertexArrayOES)
      gl3.BindVertexArrayOES(vao);
}

// the overlay's state, after saving the app's vertex array 0 attributes, unit 0 and framebuffer
static void enter(struct context *c, struct state *s)
{
   unsigned ncaps = ARRAY_SIZE(caps) - !c->es3;

   if (s->vao)
      bind_vao(c, 0);
   for (GLuint i = 0; i < 3; i++) {
      gl.GetVertexAttribiv(i, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &s->attr[i].on);
      gl.GetVertexAttribiv(i, GL_VERTEX_ATTRIB_ARRAY_SIZE, &s->attr[i].size);
      gl.GetVertexAttribiv(i, GL_VERTEX_ATTRIB_ARRAY_TYPE, &s->attr[i].type);
      gl.GetVertexAttribiv(i, GL_VERTEX_ATTRIB_ARRAY_NORMALIZED, &s->attr[i].normalized);
      gl.GetVertexAttribiv(i, GL_VERTEX_ATTRIB_ARRAY_STRIDE, &s->attr[i].stride);
      gl.GetVertexAttribiv(i, GL_VERTEX_ATTRIB_ARRAY_BUFFER_BINDING, &s->attr[i].buffer);
      gl.GetVertexAttribPointerv(i, GL_VERTEX_ATTRIB_ARRAY_POINTER, &s->attr[i].pointer);
      if (c->es3) {
         gl.GetVertexAttribiv(i, OV_VERTEX_ATTRIB_ARRAY_DIVISOR, &s->attr[i].divisor);
         gl.GetVertexAttribiv(i, OV_VERTEX_ATTRIB_ARRAY_INTEGER, &s->attr[i].integer);
         if (s->attr[i].divisor && gl3.VertexAttribDivisor)
            gl3.VertexAttribDivisor(i, 0);
      }
      gl.EnableVertexAttribArray(i);
   }
   if (s->draw_fb || s->read_fb)
      gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
   gl.ActiveTexture(GL_TEXTURE0);
   gl.GetIntegerv(GL_TEXTURE_BINDING_2D, &s->texture);
   gl.BindTexture(GL_TEXTURE_2D, c->texture);
   if (c->es3 && gl3.BindSampler) {
      gl.GetIntegerv(OV_SAMPLER_BINDING, &s->sampler);
      if (s->sampler)
         gl3.BindSampler(0, 0);
   }
   gl.UseProgram(c->program);
   gl.BindBuffer(GL_ARRAY_BUFFER, 0);
   for (unsigned i = 2; i < ncaps; i++)
      if (s->enabled[i])
         gl.Disable(caps[i]);
   gl.Enable(GL_BLEND);
   gl.Enable(GL_SCISSOR_TEST);
   // the frame's alpha stays as it is
   gl.BlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
   gl.BlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
   gl.ColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
   if (num_lines)
      gl.LineWidth(1);
}

static void leave(struct context *c, struct state *s)
{
   unsigned ncaps = ARRAY_SIZE(caps) - !c->es3;

   for (GLuint i = 0; i < 3; i++) {
      gl.BindBuffer(GL_ARRAY_BUFFER, s->attr[i].buffer);
      if (s->attr[i].integer && gl3.VertexAttribIPointer)
         gl3.VertexAttribIPointer(i, s->attr[i].size, s->attr[i].type, s->attr[i].stride, s->attr[i].pointer);
      else
         gl.VertexAttribPointer(i, s->attr[i].size, s->attr[i].type, s->attr[i].normalized, s->attr[i].stride,
                                s->attr[i].pointer);
      if (!s->attr[i].on)
         gl.DisableVertexAttribArray(i);
      if (s->attr[i].divisor && gl3.VertexAttribDivisor)
         gl3.VertexAttribDivisor(i, s->attr[i].divisor);
   }
   gl.BindBuffer(GL_ARRAY_BUFFER, s->array_buffer);
   if (s->vao)
      bind_vao(c, s->vao);
   gl.UseProgram(s->program);
   gl.BindTexture(GL_TEXTURE_2D, s->texture);
   if (s->sampler)
      gl3.BindSampler(0, s->sampler);
   gl.ActiveTexture(s->active_texture);
   if (c->es3 && (s->draw_fb || s->read_fb)) {
      gl.BindFramebuffer(OV_DRAW_FRAMEBUFFER, s->draw_fb);
      gl.BindFramebuffer(OV_READ_FRAMEBUFFER, s->read_fb);
   } else if (s->draw_fb) {
      gl.BindFramebuffer(GL_FRAMEBUFFER, s->draw_fb);
   }
   gl.Viewport(s->viewport[0], s->viewport[1], s->viewport[2], s->viewport[3]);
   gl.Scissor(s->scissor[0], s->scissor[1], s->scissor[2], s->scissor[3]);
   gl.BlendFuncSeparate(s->blend[0], s->blend[1], s->blend[2], s->blend[3]);
   gl.BlendEquationSeparate(s->blend[4], s->blend[5]);
   gl.ColorMask(s->color_mask[0], s->color_mask[1], s->color_mask[2], s->color_mask[3]);
   if (num_lines)
      gl.LineWidth(s->line_width);
   for (unsigned i = 0; i < ncaps; i++) {
      if (i < 2 && !s->enabled[i])
         gl.Disable(caps[i]);
      else if (i >= 2 && s->enabled[i])
         gl.Enable(caps[i]);
   }
}

static struct vertex corner(float x, float y, float u, float v, const float *color)
{
   return (struct vertex){x, y, u, v, {color[0], color[1], color[2], color[3]}};
}

// two triangles a quad
static unsigned add_quads(struct vertex *out, const struct quad *q, unsigned n)
{
   struct vertex *v = out;

   for (unsigned i = 0; i < n; i++, q++) {
      struct vertex a = corner(q->x1, q->y1, q->u1, q->v1, q->color), b = corner(q->x1, q->y2, q->u1, q->v2, q->color);
      struct vertex c = corner(q->x2, q->y2, q->u2, q->v2, q->color), d = corner(q->x2, q->y1, q->u2, q->v1, q->color);

      *v++ = a, *v++ = b, *v++ = c;
      *v++ = a, *v++ = c, *v++ = d;
   }
   return v - out;
}

// the box around what is drawn (a pixel more for the lines): lima only works on the tiles under it
static void scissor(const struct vertex *v, unsigned n, EGLint h)
{
   float x1 = v[0].x, y1 = v[0].y, x2 = x1, y2 = y1;

   for (unsigned i = 1; i < n; i++) {
      x1 = v[i].x < x1 ? v[i].x : x1;
      x2 = v[i].x > x2 ? v[i].x : x2;
      y1 = v[i].y < y1 ? v[i].y : y1;
      y2 = v[i].y > y2 ? v[i].y : y2;
   }
   x1 -= 1, y1 -= 1, x2 += 1, y2 += 1;
   gl.Scissor(x1, h - y2, x2 - x1, y2 - y1);
}

static void draw(struct context *c, EGLint w, EGLint h)
{
   static struct vertex v[2 * MAX_QUADS * 6 + MAX_QUADS * 2];
   struct state s;
   unsigned n = add_quads(v, rects, num_rects), tris;

   n += add_quads(v + n, glyphs, num_glyphs);
   tris = n;
   for (unsigned i = 0; i < num_lines; i++) {
      v[n++] = corner(lines[i].x1, lines[i].y1, -1, -1, lines[i].color);
      v[n++] = corner(lines[i].x2, lines[i].y2, -1, -1, lines[i].color);
   }
   save(c, &s);
   enter(c, &s);
   gl.Viewport(0, 0, w, h);
   scissor(v, n, h);
   gl.Uniform2f(c->scale, 2.0f / w, -2.0f / h);
   gl.VertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(*v), &v[0].x);
   gl.VertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(*v), &v[0].u);
   gl.VertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(*v), v[0].color);
   if (tris)
      gl.DrawArrays(GL_TRIANGLES, 0, tris);
   if (n > tris)
      gl.DrawArrays(GL_LINES, tris, n - tris);
   leave(c, &s);
}

static struct context *free_context(void)
{
   for (struct context *c = contexts; c < contexts + MAX_CONTEXTS; c++)
      if (!c->dpy)
         return c;
   return NULL;
}

// the app's own context: the overlay's objects in it, made the first time
static struct context *app_context(EGLDisplay dpy, EGLContext app)
{
   struct context *c;
   const char *version, *ext;

   for (c = contexts; c < contexts + MAX_CONTEXTS; c++)
      if (c->dpy == dpy && c->app == app)
         return c->failed ? NULL : c;
   if (!(c = free_context()))
      return NULL;
   c->dpy = dpy;
   c->app = app;
   version = (const char *)gl.GetString(GL_VERSION);
   ext = (const char *)gl.GetString(GL_EXTENSIONS);
   c->es3 = version && strncmp(version, "OpenGL ES ", 10) == 0 && version[10] >= '3';
   c->vao = c->es3 ? gl3.BindVertexArray != NULL : ext && strstr(ext, "GL_OES_vertex_array_object") && gl3.BindVertexArrayOES;
   if (!make_objects(c)) {
      c->failed = true;
      return NULL;
   }
   return c;
}

// a GLES 1 app: a GLES2 context of the overlay's own on its surface's config
static struct context *own_context(EGLDisplay dpy, EGLSurface surf)
{
   static const EGLint attribs[] = {EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE};
   struct context *c;
   EGLint id = 0, n = 0;
   EGLConfig config;

   if (!egl.QuerySurface(dpy, surf, EGL_CONFIG_ID, &id))
      return NULL;
   for (c = contexts; c < contexts + MAX_CONTEXTS; c++)
      if (c->dpy == dpy && !c->app && c->config == id)
         return c->failed ? NULL : c;
   if (!(c = free_context()))
      return NULL;
   c->dpy = dpy;
   c->config = id;
   const EGLint want[] = {EGL_CONFIG_ID, id, EGL_NONE};
   if (egl.ChooseConfig(dpy, want, &config, 1, &n) && n == 1)
      c->own = egl.CreateContext(dpy, config, EGL_NO_CONTEXT, attribs);
   if (!c->own) {
      say("no GLES2 context for a GLES 1 app's surface: no overlay on it");
      c->failed = true;
      return NULL;
   }
   return c;
}

#ifdef OV_PROFILE
static int64_t now_us(void)
{
   struct timespec t;

   clock_gettime(CLOCK_MONOTONIC, &t);
   return t.tv_sec * 1000000LL + t.tv_nsec / 1000;
}

// the overlay's time on the CPU (OV_FINISH=1: and on the GPU, once the app's frame is done)
static void profile(int64_t t0)
{
   static int64_t sum, worst;
   static unsigned n;
   int64_t d;

   if (getenv("OV_FINISH") && gl3.Finish)
      gl3.Finish();
   d = now_us() - t0;
   sum += d;
   worst = d > worst ? d : worst;
   if (++n == 300) {
      fprintf(stderr, "egl-overlay: %lld us average, %lld us worst (%u frames)\n", sum / n, worst, n);
      sum = worst = n = 0;
   }
}
#endif

// the overlay over the frame about to be swapped, from the app's context or a GLES 1 app's own one
static void overlay(EGLDisplay dpy, EGLSurface surf, EGLint w, EGLint h)
{
   EGLContext app = egl.GetCurrentContext();
   EGLSurface draw_surf = egl.GetCurrentSurface(EGL_DRAW), read_surf = egl.GetCurrentSurface(EGL_READ);
   EGLint version = 0;
   struct context *c;

   if (app == EGL_NO_CONTEXT || draw_surf != surf || !load_gl())
      return;
   egl.QueryContext(dpy, app, EGL_CONTEXT_CLIENT_VERSION, &version);
#ifdef OV_PROFILE
   if (getenv("OV_FINISH") && gl3.Finish)
      gl3.Finish();
   int64_t t0 = now_us();
#endif
   if (version >= 2) {
      if ((c = app_context(dpy, app)))
         draw(c, w, h);
   } else {
      EGLenum api = egl.QueryAPI();

      if (api != EGL_OPENGL_ES_API)
         egl.BindAPI(EGL_OPENGL_ES_API);
      if ((c = own_context(dpy, surf)) && egl.MakeCurrent(dpy, surf, surf, c->own)) {
         if (c->program || make_objects(c))
            draw(c, w, h);
         else
            c->failed = true;
         if (!egl.MakeCurrent(dpy, draw_surf, read_surf, app))
            say("couldn't give the app its context back");
      }
      if (api != EGL_OPENGL_ES_API)
         egl.BindAPI(api);
   }
#ifdef OV_PROFILE
   profile(t0);
#endif
}

static EGLBoolean swap(EGLDisplay dpy, EGLSurface surf, const EGLint *r, EGLint n, swap_damage_fn damage)
{
   EGLint w = 0, h = 0;

   pthread_once(&once, load);
   if (!loaded)
      return EGL_FALSE;
   pthread_mutex_lock(&lock);
   int64_t now = now_ms();
   bool graphs = graphs_update(now), hud = hud_update(now);

   num_rects = num_glyphs = num_lines = 0;
   if ((graphs || hud) && egl.QuerySurface(dpy, surf, EGL_WIDTH, &w) &&
       egl.QuerySurface(dpy, surf, EGL_HEIGHT, &h) && w > 0 && h > 0) {
      graphs_layout(w, h);
      hud_layout(w);
   }
   if (num_rects || num_glyphs || num_lines)
      overlay(dpy, surf, w, h);
   pthread_mutex_unlock(&lock);
   return damage ? damage(dpy, surf, r, n) : egl.SwapBuffers(dpy, surf);
}

EXPORT EGLBoolean eglSwapBuffers(EGLDisplay dpy, EGLSurface surf)
{
   return swap(dpy, surf, NULL, 0, NULL);
}

static EGLBoolean swap_damage_khr(EGLDisplay dpy, EGLSurface surf, const EGLint *r, EGLint n)
{
   return swap(dpy, surf, r, n, egl.SwapBuffersWithDamageKHR);
}

static EGLBoolean swap_damage_ext(EGLDisplay dpy, EGLSurface surf, const EGLint *r, EGLint n)
{
   return swap(dpy, surf, r, n, egl.SwapBuffersWithDamageEXT);
}

// the overlay's objects go with the context they live in
EXPORT EGLBoolean eglDestroyContext(EGLDisplay dpy, EGLContext ctx)
{
   pthread_once(&once, load);
   if (!loaded)
      return EGL_FALSE;
   pthread_mutex_lock(&lock);
   for (struct context *c = contexts; c < contexts + MAX_CONTEXTS; c++)
      if (c->dpy == dpy && c->app == ctx)
         memset(c, 0, sizeof(*c));
   pthread_mutex_unlock(&lock);
   return egl.DestroyContext(dpy, ctx);
}

// and the display's contexts with it
EXPORT EGLBoolean eglTerminate(EGLDisplay dpy)
{
   pthread_once(&once, load);
   if (!loaded)
      return EGL_FALSE;
   pthread_mutex_lock(&lock);
   for (struct context *c = contexts; c < contexts + MAX_CONTEXTS; c++)
      if (c->dpy == dpy)
         memset(c, 0, sizeof(*c));
   pthread_mutex_unlock(&lock);
   return egl.Terminate(dpy);
}

EXPORT __eglMustCastToProperFunctionPointerType eglGetProcAddress(const char *name)
{
   pthread_once(&once, load);
   if (!loaded || !name)
      return NULL;
   if (!strcmp(name, "eglSwapBuffers"))
      return (proc)eglSwapBuffers;
   if (!strcmp(name, "eglDestroyContext"))
      return (proc)eglDestroyContext;
   if (!strcmp(name, "eglTerminate"))
      return (proc)eglTerminate;
   if (!strcmp(name, "eglGetProcAddress"))
      return (proc)eglGetProcAddress;
   if (!strcmp(name, "eglSwapBuffersWithDamageKHR"))
      return egl.SwapBuffersWithDamageKHR ? (proc)swap_damage_khr : NULL;
   if (!strcmp(name, "eglSwapBuffersWithDamageEXT"))
      return egl.SwapBuffersWithDamageEXT ? (proc)swap_damage_ext : NULL;
   return egl.GetProcAddress(name);
}
