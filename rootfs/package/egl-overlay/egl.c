// The libEGL apps load. Every EGL call goes to the GPU driver's own (libEGL-driver.so.1: Mesa's libEGL, or ARM's
// libMali.so from /usr/lib/mali, which appd puts first in LD_LIBRARY_PATH): this library only defines what it needs to
// see. eglSwapBuffers draws the overlay (hud.c) over the frame first, in a GLES2 context of its own on the app's
// surface, so the app's GL state is never touched.
#define _GNU_SOURCE
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <dlfcn.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "font.h"
#include "overlay.h"

// only what this library defines is exported: the rest of the driver's EGL is found behind it
#define EXPORT __attribute__((visibility("default")))
#define MAX_QUADS 512
#define MAX_CONTEXTS 4
#define FONT_W 128
#define FONT_H 256

typedef void (*proc)(void);
typedef EGLBoolean (*swap_damage_fn)(EGLDisplay, EGLSurface, const EGLint *, EGLint);

static struct {
   EGLBoolean (*SwapBuffers)(EGLDisplay, EGLSurface);
   swap_damage_fn SwapBuffersWithDamageKHR, SwapBuffersWithDamageEXT;
   proc (*GetProcAddress)(const char *);
   EGLBoolean (*Terminate)(EGLDisplay);
   EGLContext (*GetCurrentContext)(void);
   EGLSurface (*GetCurrentSurface)(EGLint);
   EGLBoolean (*MakeCurrent)(EGLDisplay, EGLSurface, EGLSurface, EGLContext);
   EGLContext (*CreateContext)(EGLDisplay, EGLConfig, EGLContext, const EGLint *);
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
   PFNGLENABLEPROC Enable;
   PFNGLBLENDFUNCSEPARATEPROC BlendFuncSeparate;
   PFNGLVIEWPORTPROC Viewport;
   PFNGLVERTEXATTRIBPOINTERPROC VertexAttribPointer;
   PFNGLENABLEVERTEXATTRIBARRAYPROC EnableVertexAttribArray;
   PFNGLDRAWARRAYSPROC DrawArrays;
   PFNGLFINISHPROC Finish;
   PFNGLSCISSORPROC Scissor;
} gl;

static const char *gl_names[] = {
   "glCreateShader", "glShaderSource", "glCompileShader", "glGetShaderiv", "glCreateProgram", "glAttachShader",
   "glBindAttribLocation", "glLinkProgram", "glGetProgramiv", "glUseProgram", "glGetUniformLocation", "glUniform2f",
   "glGenTextures", "glBindTexture", "glTexParameteri", "glTexImage2D", "glPixelStorei", "glEnable",
   "glBlendFuncSeparate", "glViewport", "glVertexAttribPointer", "glEnableVertexAttribArray", "glDrawArrays", "glFinish", "glScissor",
};
_Static_assert(sizeof(gl) == sizeof(gl_names) / sizeof(gl_names[0]) * sizeof(void *), "gl and gl_names differ");

// one context per display and config; failed: none could be made, the overlay stays off on that config
static struct context {
   EGLDisplay dpy;
   EGLint config;
   EGLContext ctx;
   bool failed;
   GLuint program;
   GLint scale;
} contexts[MAX_CONTEXTS];

struct quad {
   float x1, y1, x2, y2, u1, v1, u2, v2, color[4];
};
static struct quad rects[MAX_QUADS], glyphs[MAX_QUADS];
static unsigned num_rects, num_glyphs;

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
   egl.GetCurrentContext = dlsym(lib, "eglGetCurrentContext");
   egl.GetCurrentSurface = dlsym(lib, "eglGetCurrentSurface");
   egl.MakeCurrent = dlsym(lib, "eglMakeCurrent");
   egl.CreateContext = dlsym(lib, "eglCreateContext");
   egl.QuerySurface = dlsym(lib, "eglQuerySurface");
   egl.ChooseConfig = dlsym(lib, "eglChooseConfig");
   egl.QueryAPI = dlsym(lib, "eglQueryAPI");
   egl.BindAPI = dlsym(lib, "eglBindAPI");
   if (!egl.SwapBuffers || !egl.GetProcAddress || !egl.Terminate || !egl.GetCurrentContext ||
       !egl.GetCurrentSurface || !egl.MakeCurrent || !egl.CreateContext || !egl.QuerySurface ||
       !egl.ChooseConfig || !egl.QueryAPI || !egl.BindAPI) {
      say("the driver's EGL lacks a core function");
      return;
   }
   egl.SwapBuffersWithDamageKHR = (swap_damage_fn)egl.GetProcAddress("eglSwapBuffersWithDamageKHR");
   egl.SwapBuffersWithDamageEXT = (swap_damage_fn)egl.GetProcAddress("eglSwapBuffersWithDamageEXT");
   loaded = true;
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
   for (unsigned i = 0; i < sizeof(gl_names) / sizeof(gl_names[0]); i++) {
      void *f = lib ? dlsym(lib, gl_names[i]) : NULL;
      if (!f)
         f = (void *)egl.GetProcAddress(gl_names[i]);
      if (!f) {
         say("the driver's GLES2 lacks a function");
         return false;
      }
      memcpy((char *)&gl + i * sizeof(void *), &f, sizeof(void *));
   }
   state = 1;
   return true;
}

static int64_t now_ms(void)
{
   struct timespec t;

   clock_gettime(CLOCK_MONOTONIC, &t);
   return t.tv_sec * 1000LL + t.tv_nsec / 1000000;
}

#ifdef OV_PROFILE
static int64_t now_us(void)
{
   struct timespec t;

   clock_gettime(CLOCK_MONOTONIC, &t);
   return t.tv_sec * 1000000LL + t.tv_nsec / 1000;
}

static void profile(int64_t t0)
{
   static int64_t sum, worst;
   static unsigned n;
   int64_t d;

   gl.Finish();
   d = now_us() - t0;
   sum += d;
   worst = d > worst ? d : worst;
   if (++n == 300) {
      fprintf(stderr, "egl-overlay: pass %lld us average, %lld us worst (%u frames)\n", sum / n, worst, n);
      sum = worst = n = 0;
   }
}
#endif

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

static GLuint shader(GLenum type, const char *src)
{
   GLuint s = gl.CreateShader(type);
   GLint ok = 0;

   gl.ShaderSource(s, 1, &src, NULL);
   gl.CompileShader(s);
   gl.GetShaderiv(s, GL_COMPILE_STATUS, &ok);
   return ok ? s : 0;
}

// the context's program, font and blending, once: nothing else ever changes them
static bool gl_setup(struct context *c)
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
   GLuint v, f, p, tex;
   GLint ok = 0;

   if (c->program)
      return true;
   if (!load_gl())
      return false;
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
   gl.GetProgramiv(p, GL_LINK_STATUS, &ok);
   if (!ok) {
      say("program didn't link");
      return false;
   }
   gl.UseProgram(p);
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
   gl.GenTextures(1, &tex);
   gl.BindTexture(GL_TEXTURE_2D, tex);
   gl.PixelStorei(GL_UNPACK_ALIGNMENT, 1);
   gl.TexImage2D(GL_TEXTURE_2D, 0, GL_LUMINANCE, FONT_W, FONT_H, 0, GL_LUMINANCE, GL_UNSIGNED_BYTE, pixels);
   gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
   gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
   gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
   gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

   // the frame's alpha stays as it is
   gl.Enable(GL_BLEND);
   gl.Enable(GL_SCISSOR_TEST);
   gl.BlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
   for (GLuint i = 0; i < 3; i++)
      gl.EnableVertexAttribArray(i);
   c->program = p;
   return true;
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

// the box around what is drawn, so that lima's job reads back and writes only the tiles under it
static void scissor(const struct vertex *v, unsigned n, EGLint h)
{
   float x1 = v[0].x, y1 = v[0].y, x2 = x1, y2 = y1;

   for (unsigned i = 1; i < n; i++) {
      x1 = v[i].x < x1 ? v[i].x : x1;
      x2 = v[i].x > x2 ? v[i].x : x2;
      y1 = v[i].y < y1 ? v[i].y : y1;
      y2 = v[i].y > y2 ? v[i].y : y2;
   }
   gl.Scissor(x1, h - y2, x2 - x1, y2 - y1);
}

static void draw(struct context *c, EGLint w, EGLint h)
{
   static struct vertex v[2 * MAX_QUADS * 6];
   unsigned n = add_quads(v, rects, num_rects);

   n += add_quads(v + n, glyphs, num_glyphs);
   gl.Viewport(0, 0, w, h);
   scissor(v, n, h);
   gl.Uniform2f(c->scale, 2.0f / w, -2.0f / h);
   gl.VertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(*v), &v[0].x);
   gl.VertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(*v), &v[0].u);
   gl.VertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(*v), v[0].color);
   gl.DrawArrays(GL_TRIANGLES, 0, n);
}

static struct context *context_for(EGLDisplay dpy, EGLSurface surf)
{
   static const EGLint attribs[] = {EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE};
   struct context *c, *free = NULL;
   EGLint id = 0, n = 0;
   EGLConfig config;

   if (!egl.QuerySurface(dpy, surf, EGL_CONFIG_ID, &id))
      return NULL;
   for (c = contexts; c < contexts + MAX_CONTEXTS; c++) {
      if (c->dpy == dpy && c->config == id)
         return c->failed ? NULL : c;
      if (!c->dpy && !free)
         free = c;
   }
   if (!free)
      return NULL;
   c = free;
   c->dpy = dpy;
   c->config = id;
   const EGLint want[] = {EGL_CONFIG_ID, id, EGL_NONE};
   if (egl.ChooseConfig(dpy, want, &config, 1, &n) && n == 1)
      c->ctx = egl.CreateContext(dpy, config, EGL_NO_CONTEXT, attribs);
   if (!c->ctx) {
      say("no GLES2 context for the app's surface: no overlay on it");
      c->failed = true;
      return NULL;
   }
   return c;
}

static EGLBoolean swap(EGLDisplay dpy, EGLSurface surf, const EGLint *rects_in, EGLint n_rects, swap_damage_fn damage)
{
   EGLint w = 0, h = 0;
   EGLBoolean ok;

   pthread_once(&once, load);
   if (!loaded)
      return EGL_FALSE;
   pthread_mutex_lock(&lock);
   num_rects = num_glyphs = 0;
   if (hud_update(now_ms()) && egl.QuerySurface(dpy, surf, EGL_WIDTH, &w) &&
       egl.QuerySurface(dpy, surf, EGL_HEIGHT, &h) && w > 0 && h > 0)
      hud_layout(w);
   if (!num_rects && !num_glyphs) {
      pthread_mutex_unlock(&lock);
      return damage ? damage(dpy, surf, rects_in, n_rects) : egl.SwapBuffers(dpy, surf);
   }

   EGLContext app = egl.GetCurrentContext();
   EGLSurface draw_surf = egl.GetCurrentSurface(EGL_DRAW), read_surf = egl.GetCurrentSurface(EGL_READ);
   EGLenum api = egl.QueryAPI();
   struct context *c = NULL;

   if (app != EGL_NO_CONTEXT && draw_surf == surf) {
      if (api != EGL_OPENGL_ES_API)
         egl.BindAPI(EGL_OPENGL_ES_API);
      c = context_for(dpy, surf);
   }
#ifdef OV_PROFILE
   // the overlay's own pass (context switch, the frame read back, the drawing), once the app's frame is done
   int64_t t0 = 0;
   if (c && load_gl()) {
      gl.Finish();
      t0 = now_us();
   }
#endif
   if (c && egl.MakeCurrent(dpy, surf, surf, c->ctx)) {
      if (gl_setup(c))
         draw(c, w, h);
#ifdef OV_PROFILE
      if (t0)
         profile(t0);
#endif
      ok = damage ? damage(dpy, surf, rects_in, n_rects) : egl.SwapBuffers(dpy, surf);
      if (!egl.MakeCurrent(dpy, draw_surf, read_surf, app))
         say("couldn't give the app its context back");
   } else {
      ok = damage ? damage(dpy, surf, rects_in, n_rects) : egl.SwapBuffers(dpy, surf);
   }
   if (c && api != EGL_OPENGL_ES_API)
      egl.BindAPI(api);
   pthread_mutex_unlock(&lock);
   return ok;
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

// the display's contexts go with it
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
