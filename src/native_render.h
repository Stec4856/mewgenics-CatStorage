/* native_render.h -- in-game render output for CatStorage, no window of its own.
 *
 * CONTRACT (single translation unit, pure C, zig cc):
 *   - Include this header AFTER defining BOTH of these:
 *         static const unsigned char *native_pixels(int width, int height);
 *         static unsigned native_revision;
 *     native_pixels(width, height) is called on the render thread once per
 *     frame with the game's drawable size in pixels (from the GL viewport,
 *     i.e. the letterboxed content rect). It returns top-down BGRA,
 *     premultiplied alpha, tightly packed, valid for the duration of the
 *     call -- or NULL for "nothing to draw this frame".
 *     native_revision is YOUR counter: increment it whenever the pixel
 *     content changes. While it is unchanged the already-uploaded texture
 *     is reused and the upload is skipped entirely (the quad still draws,
 *     at the cost of one draw call per frame). It is read once per frame,
 *     right after native_pixels returns non-NULL.
 *   - Call native_start(mj.GetGameBase()) once after Mewjector is resolved;
 *     it returns 1 when the render hook is installed, 0 otherwise. If it
 *     returns 0 because SDL was not initialised yet, calling
 *     native_retry_install() from any periodic game-thread hook retries.
 *   - Link opengl32:  -lopengl32
 *   Input, the game window and pixel production are NOT this file's concern.
 *
 * WHY THE SDL_DYNAPI SWAP SLOT (evidence, not guesswork):
 *   Mewgenics presents on a GL 3.2 core context through SDL3 compiled with
 *   its dynamic-API shim: every SDL_* call indirects through a jump table in
 *   .data. Both shipped in-process mods of this game agree on the mechanism:
 *     - mgmp (mgmp-main/src/session/mgmp_overlay.cpp, kRva_SdlSwapSlot in
 *       src/core/mgmp_addresses.h): writes the table slot for
 *       SDL_GL_SwapWindow, calls the previous value as the trampoline.
 *       "Writing the slot is ... the indirection SDL_DYNAPI exists to
 *       provide, the table is in .data and already writable, and 'call the
 *       previous value' is the trampoline for free."
 *     - combat_roster (combat_roster/.../src/overlay.cpp) writes the same
 *       slot lazily, refusing while the slot still points at SDL's default
 *       stub: the stub re-reads its own slot, so chaining into it after
 *       replacing the slot would recurse forever.
 *   Both are pinned to THIS build: imagebase 0x140000000, SizeOfImage
 *   0x1574000 -- the same SizeOfImage as the exe build 25143593 that
 *   CatStorage targets (mgmp pins SHA256 4127cd6a...eb77ea). We do not trust
 *   the RVA beyond that: if the slot does not hold an executable function
 *   pointer, native_start refuses instead of guessing.
 *   Because we chain, cooperating mods (mgmp peer cursors, combat_roster
 *   panel) keep working: whoever writes the slot later chains to us.
 *
 *   The slot is written at native_start time. Mods load after
 *   SDL_InitDynamicAPI has run, so the retry loop combat_roster needs from
 *   FrameBegin is usually unnecessary -- but the stub check is kept, and
 *   native_retry_install() covers the early-call case for free.
 *
 * WHAT WE DRAW: one fullscreen textured quad (NDC -1..1) into the default
 * framebuffer, BEFORE the previous swap implementation runs -- after it,
 * the buffer has been presented and reused. Premultiplied alpha needs blend
 * func (ONE, ONE_MINUS_SRC_ALPHA). BGRA uploads as GL_BGRA/GL_UNSIGNED_BYTE
 * (core since GL 1.2), no CPU swizzle. The texture V coordinate is flipped
 * in the vertex data because the provider is top-down.
 *
 * STATE DISCIPLINE (the failure modes mgmp hit and documented):
 *   - a bound GL_PIXEL_UNPACK_BUFFER silently turns the pixels pointer into
 *     an offset into someone else's buffer, no GL error -- unbind, restore;
 *   - stale GL_UNPACK_* pixel store state shears the upload silently --
 *     snapshot all of it, set defaults, restore;
 *   - a leftover framebuffer binding would draw offscreen -- bind draw and
 *     read framebuffer 0, restore both;
 *   - the drawable size comes from glGetIntegerv(GL_VIEWPORT) -- what the
 *     game itself rendered through -- never from GetClientRect(WindowFromDC)
 *     (measured wrong by mgmp: 958x1120 vs a real 958x539) and never from an
 *     SDL function resolved statically (the dynapi default-stub trap).
 *   We never call glViewport: the quad is fullscreen NDC, so the game's own
 *   viewport decides placement. Everything else we touch (program, vao,
 *   array buffer, texture binding, active texture, blend func + enables,
 *   scissor/depth/cull enables) is snapshotted and restored bit-for-bit.
 *
 * CONTEXT RECREATION: the game recreates its GL context on resolution
 * change. Names belong to the old context, so glIsProgram() re-checks every
 * frame and objects are rebuilt in the current context; dead names are
 * abandoned, NEVER glDelete'd (the numbers may now belong to the game).
 * Up to four distinct live contexts each get their own object set.
 *
 * NOT DONE, by the task's constraints: no window created, no input hooks,
 * no system DLL modification (opengl32 is only LoadLibrary/GetProcAddress'd,
 * never written), no writes to the game beyond the single SDL_DYNAPI slot --
 * the interception mechanism SDL itself provides -- and nothing touches the
 * game's files or saves.
 */

#ifndef NATIVE_RENDER_H
#define NATIVE_RENDER_H

#include <windows.h>
#include <stdint.h>
#include <GL/gl.h>
#include <string.h>

/* native_pixels and native_revision must already be defined by the
 * including translation unit (see the contract above). */
static const unsigned char *native_pixels(int width, int height);

/* SDL_GL_SwapWindow's SDL_DYNAPI jump-table slot, build 25143593 /
 * SizeOfImage 0x1574000 -- mgmp kRva_SdlSwapSlot, independently reproduced
 * by combat_roster kRva_SwapSlot from the thunk's own jmp operand. */
#define NR_RVA_SDL_SWAP_SLOT 0x012E7650u

/* ---- local GL slice ------------------------------------------------------
 * Declared by hand, as in mgmp_overlay: everything past 1.1 comes through
 * wglGetProcAddress anyway, so headers buy only the enum names. */
typedef unsigned int  NRenum;
typedef unsigned int  NRuint;
typedef int           NRint;
typedef int           NRsizei;
typedef unsigned char NRboolean;
typedef char          NRchar;
typedef float         NRfloat;
typedef ptrdiff_t     NRsizeiptr;
typedef void*         NRhglrc;

typedef struct {
    /* GL 1.1, straight out of opengl32.dll's export table. */
    void     (__stdcall *Enable)(NRenum);
    void     (__stdcall *Disable)(NRenum);
    NRboolean(__stdcall *IsEnabled)(NRenum);
    void     (__stdcall *GetIntegerv)(NRenum, NRint*);
    void (__stdcall *BlendFuncSeparate)(NRenum,NRenum,NRenum,NRenum);
    void (__stdcall *BlendEquationSeparate)(NRenum,NRenum);
    void     (__stdcall *BlendFunc)(NRenum, NRenum);
    void     (__stdcall *DrawArrays)(NRenum, NRint, NRsizei);
    void     (__stdcall *GenTextures)(NRsizei, NRuint*);
    void     (__stdcall *BindTexture)(NRenum, NRuint);
    void     (__stdcall *TexImage2D)(NRenum, NRint, NRint, NRsizei, NRsizei, NRint, NRenum, NRenum, const void*);
    void     (__stdcall *TexParameteri)(NRenum, NRenum, NRint);
    void     (__stdcall *PixelStorei)(NRenum, NRint);
    /* 2.0+/3.0+, resolved through wglGetProcAddress. */
    NRuint (__stdcall *CreateShader)(NRenum);
    void   (__stdcall *ShaderSource)(NRuint, NRsizei, const NRchar* const*, const NRint*);
    void   (__stdcall *CompileShader)(NRuint);
    void   (__stdcall *GetShaderiv)(NRuint, NRenum, NRint*);
    void   (__stdcall *DeleteShader)(NRuint);
    NRuint (__stdcall *CreateProgram)(void);
    void   (__stdcall *AttachShader)(NRuint, NRuint);
    void   (__stdcall *LinkProgram)(NRuint);
    void   (__stdcall *GetProgramiv)(NRuint, NRenum, NRint*);
    void   (__stdcall *UseProgram)(NRuint);
    NRint  (__stdcall *GetUniformLocation)(NRuint, const NRchar*);
    void   (__stdcall *Uniform1i)(NRint, NRint);
    void   (__stdcall *GenBuffers)(NRsizei, NRuint*);
    void   (__stdcall *BindBuffer)(NRenum, NRuint);
    void   (__stdcall *BufferData)(NRenum, NRsizeiptr, const void*, NRenum);
    void   (__stdcall *GenVertexArrays)(NRsizei, NRuint*);
    void   (__stdcall *BindVertexArray)(NRuint);
    void   (__stdcall *EnableVertexAttribArray)(NRuint);
    void   (__stdcall *VertexAttribPointer)(NRuint, NRint, NRenum, NRboolean, NRsizei, const void*);
    void   (__stdcall *BindAttribLocation)(NRuint, NRuint, const NRchar*);
    NRboolean(__stdcall *IsProgram)(NRuint);
    void   (__stdcall *BindFramebuffer)(NRenum, NRuint);
    void   (__stdcall *ActiveTexture)(NRenum);
} NRgl;

enum {
    NR_TRIANGLES             = 0x0004,
    NR_BLEND                 = 0x0BE2,
    NR_ONE                   = 1,
    NR_ONE_MINUS_SRC_ALPHA   = 0x0303,
    NR_BLEND_SRC             = 0x0BE1,
    NR_BLEND_DST             = 0x0BE0,
    NR_DEPTH_TEST            = 0x0B71,
    NR_CULL_FACE             = 0x0B44,
    NR_SCISSOR_TEST          = 0x0C11,
    NR_TEXTURE_2D            = 0x0DE1,
    NR_TEXTURE_BINDING_2D    = 0x8069,
    NR_TEXTURE0              = 0x84C0,
    NR_ACTIVE_TEXTURE        = 0x84E0,
    NR_RGBA                  = 0x1908,
    NR_BGRA                  = 0x80E1,
    NR_UNSIGNED_BYTE         = 0x1401,
    NR_LINEAR                = 0x2601,
    NR_CLAMP_TO_EDGE         = 0x812F,
    NR_TEXTURE_MIN_FILTER    = 0x2801,
    NR_TEXTURE_MAG_FILTER    = 0x2800,
    NR_TEXTURE_WRAP_S        = 0x2802,
    NR_TEXTURE_WRAP_T        = 0x2803,
    NR_FLOAT                 = 0x1406,
    NR_VIEWPORT              = 0x0BA2,
    NR_FRAGMENT_SHADER       = 0x8B30,
    NR_VERTEX_SHADER         = 0x8B31,
    NR_COMPILE_STATUS        = 0x8B81,
    NR_LINK_STATUS           = 0x8B82,
    NR_CURRENT_PROGRAM       = 0x8B8D,
    NR_ARRAY_BUFFER          = 0x8892,
    NR_ARRAY_BUFFER_BINDING  = 0x8894,
    NR_STATIC_DRAW           = 0x88E4,
    NR_VERTEX_ARRAY_BINDING  = 0x85B5,
    NR_DRAW_FRAMEBUFFER      = 0x8CA9,
    NR_READ_FRAMEBUFFER      = 0x8CA8,
    NR_DRAW_FRAMEBUFFER_BINDING = 0x8CA6,
    NR_READ_FRAMEBUFFER_BINDING = 0x8CAA,
    NR_PIXEL_UNPACK_BUFFER   = 0x88EC,
    NR_PIXEL_UNPACK_BINDING  = 0x88EF,
    NR_UNPACK_SWAP_BYTES     = 0x0CF0,
    NR_UNPACK_LSB_FIRST      = 0x0CF1,
    NR_UNPACK_ROW_LENGTH     = 0x0CF2,
    NR_UNPACK_SKIP_ROWS      = 0x0CF3,
    NR_UNPACK_SKIP_PIXELS    = 0x0CF4,
    NR_UNPACK_ALIGNMENT      = 0x0CF5,
    NR_UNPACK_SKIP_IMAGES    = 0x806D,
    NR_UNPACK_IMAGE_HEIGHT   = 0x806E,
};

/* The eight UNPACK_* switches in enum order, and their documented defaults
 * (alignment 4 is right for tightly packed 4-byte pixels). */
static const NRenum nr_unpack_en[8] = {
    NR_UNPACK_SWAP_BYTES, NR_UNPACK_LSB_FIRST, NR_UNPACK_ROW_LENGTH,
    NR_UNPACK_SKIP_ROWS, NR_UNPACK_SKIP_PIXELS, NR_UNPACK_ALIGNMENT,
    NR_UNPACK_SKIP_IMAGES, NR_UNPACK_IMAGE_HEIGHT,
};
static const NRint nr_unpack_def[8] = { 0, 0, 0, 0, 0, 4, 0, 0 };

typedef struct {
    NRint blend_en, depth_en, cull_en, scissor_en;
    NRint blend_src, blend_dst,src_a,dst_a,eq_rgb,eq_a;
    NRint unpack[8];
    NRint prog, vao, vbo, draw_fb, read_fb, unpack_pbo, tex, active_tex;
} NRsave;

typedef int (__cdecl *NRfn_swap)(void *window);   /* SDL_GL_SwapWindow -> bool */

typedef struct {
    NRuint prog, vao, vbo, tex;
    NRint  u_tex;
    int    tex_w, tex_h;
    unsigned rev;           /* native_revision the uploaded texels belong to */
    int    have_texels;     /* tex_w/tex_h/rev describe real content */
    NRhglrc owner;          /* the context these names belong to */
    int    built;
} NRctx;

#define NR_MAX_CTX 4

typedef struct {
    uintptr_t base;
    void    **slot;
    NRfn_swap prev;
    int       installed;
    volatile LONG dead;       /* a fault in our own draw disabled us forever */



    int       gl_ok;
    NRgl      gl;
    NRctx     ctx[NR_MAX_CTX];
} NRstate;

static NRstate nr;

/* Readable, without SEH (zig cc cannot compile __try/__except -- verified):
 * the same VirtualQuery gate CatStorage.c already uses. */
static int nr_readable(uintptr_t a, size_t n){
    MEMORY_BASIC_INFORMATION mbi;
    uintptr_t end;
    if(a < 0x10000 || !n || n > UINTPTR_MAX - a) return 0;
    end = a + n;
    while(a < end){
        uintptr_t region_end;
        if(!VirtualQuery((void*)a, &mbi, sizeof mbi)) return 0;
        if(mbi.State != MEM_COMMIT) return 0;
        if(mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) return 0;
        region_end = (uintptr_t)mbi.BaseAddress + mbi.RegionSize;
        if(region_end <= a) return 0;
        a = region_end;
    }
    return 1;
}

/* The default stub SDL leaves in a slot before SDL_InitDynamicAPI runs ends
 * in `jmp [slot]` -- it re-reads its own slot. Chaining to it after we have
 * replaced the slot would call us forever, so a slot whose target still
 * references the slot itself is not ready yet. (combat_roster overlay.cpp,
 * points_to_default_stub, the same decode.) */
static int nr_points_to_default_stub(const uint8_t *fn){
    uint8_t code[96];
    size_t i;
    if(!nr_readable((uintptr_t)fn, sizeof code)) return 1;  /* cannot prove otherwise */
    memcpy(code, fn, sizeof code);
    for(i = 0; i + 6 <= sizeof code; i++){
        size_t len = 0;
        int32_t rel;
        if(code[i] == 0xFF && code[i+1] == 0x25) len = 6;                    /* jmp [rip+x] */
        else if(i + 7 <= sizeof code && code[i] == 0x48 && code[i+1] == 0x8B && code[i+2] == 0x05) len = 7; /* mov rax,[rip+x] */
        if(!len) continue;
        memcpy(&rel, code + i + len - 4, 4);
        if(fn + i + len + rel == (const uint8_t*)nr.slot) return 1;
    }
    return 0;
}

static int nr_executable(uintptr_t a){
    MEMORY_BASIC_INFORMATION mbi;
    if(!VirtualQuery((void*)a, &mbi, sizeof mbi)) return 0;
    if(mbi.State != MEM_COMMIT) return 0;
    return (mbi.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) != 0;
}

typedef NRhglrc (__stdcall *NRfn_wglcc)(void);
static int nr_resolve_gl(void){
    HMODULE ogl = GetModuleHandleA("opengl32.dll");
    typedef void* (__stdcall *fn_wgpa)(const char*);
    fn_wgpa wgl;
    struct { void **slot; const char *name; int modern; } binds[] = {
        { (void**)&nr.gl.Enable,        "glEnable",        0 },
        { (void**)&nr.gl.Disable,       "glDisable",       0 },
        { (void**)&nr.gl.IsEnabled,     "glIsEnabled",     0 },
        { (void**)&nr.gl.GetIntegerv,   "glGetIntegerv",   0 },
        { (void**)&nr.gl.BlendFuncSeparate,"glBlendFuncSeparate",1 },
        { (void**)&nr.gl.BlendEquationSeparate,"glBlendEquationSeparate",1 },
        { (void**)&nr.gl.BlendFunc,     "glBlendFunc",     0 },
        { (void**)&nr.gl.DrawArrays,    "glDrawArrays",    0 },
        { (void**)&nr.gl.GenTextures,   "glGenTextures",   0 },
        { (void**)&nr.gl.BindTexture,   "glBindTexture",   0 },
        { (void**)&nr.gl.TexImage2D,    "glTexImage2D",    0 },
        { (void**)&nr.gl.TexParameteri, "glTexParameteri", 0 },
        { (void**)&nr.gl.PixelStorei,   "glPixelStorei",   0 },
        { (void**)&nr.gl.CreateShader,  "glCreateShader",  1 },
        { (void**)&nr.gl.ShaderSource,  "glShaderSource",  1 },
        { (void**)&nr.gl.CompileShader, "glCompileShader", 1 },
        { (void**)&nr.gl.GetShaderiv,   "glGetShaderiv",   1 },
        { (void**)&nr.gl.DeleteShader,  "glDeleteShader",  1 },
        { (void**)&nr.gl.CreateProgram, "glCreateProgram", 1 },
        { (void**)&nr.gl.AttachShader,  "glAttachShader",  1 },
        { (void**)&nr.gl.LinkProgram,   "glLinkProgram",   1 },
        { (void**)&nr.gl.GetProgramiv,  "glGetProgramiv",  1 },
        { (void**)&nr.gl.UseProgram,    "glUseProgram",    1 },
        { (void**)&nr.gl.GetUniformLocation, "glGetUniformLocation", 1 },
        { (void**)&nr.gl.Uniform1i,     "glUniform1i",     1 },
        { (void**)&nr.gl.GenBuffers,    "glGenBuffers",    1 },
        { (void**)&nr.gl.BindBuffer,    "glBindBuffer",    1 },
        { (void**)&nr.gl.BufferData,    "glBufferData",    1 },
        { (void**)&nr.gl.GenVertexArrays, "glGenVertexArrays", 1 },
        { (void**)&nr.gl.BindVertexArray, "glBindVertexArray", 1 },
        { (void**)&nr.gl.EnableVertexAttribArray, "glEnableVertexAttribArray", 1 },
        { (void**)&nr.gl.VertexAttribPointer, "glVertexAttribPointer", 1 },
        { (void**)&nr.gl.BindAttribLocation, "glBindAttribLocation", 1 },
        { (void**)&nr.gl.IsProgram,     "glIsProgram",     1 },
        { (void**)&nr.gl.BindFramebuffer, "glBindFramebuffer", 1 },
        { (void**)&nr.gl.ActiveTexture, "glActiveTexture", 1 },
    };
    size_t i;
    if(!ogl) ogl = LoadLibraryA("opengl32.dll");
    if(!ogl) return 0;
    wgl = (fn_wgpa)GetProcAddress(ogl, "wglGetProcAddress");
    if(!wgl) return 0;
    for(i = 0; i < sizeof binds / sizeof binds[0]; i++){
        void *p = binds[i].modern ? wgl(binds[i].name) : (void*)GetProcAddress(ogl, binds[i].name);
        if(!p && binds[i].modern) p = (void*)GetProcAddress(ogl, binds[i].name);
        if(!p) return 0;
        *binds[i].slot = p;
    }
    return 1;
}

/* The vertex shader takes NDC directly -- mgmp's lesson: a two-uniform
 * transform in the shader cost them a debugging session; constant vertices
 * leave nothing in the shader but the sampler. The texture V is flipped in
 * the vertex data because the provider is top-down. */
static const NRchar nr_vs[] =
    "#version 150\n"
    "in vec2 aPos;\n"
    "in vec2 aUV;\n"
    "out vec2 vUV;\n"
    "void main() {\n"
    "  vUV = aUV;\n"
    "  gl_Position = vec4(aPos, 0.0, 1.0);\n"
    "}\n";

static const NRchar nr_fs[] =
    "#version 150\n"
    "in vec2 vUV;\n"
    "uniform sampler2D uTex;\n"
    "out vec4 oColour;\n"
    "void main() {\n"
    "  oColour = texture(uTex, vUV);\n"   /* already premultiplied */
    "}\n";

static NRuint nr_compile(NRenum kind, const NRchar *src){
    NRuint sh = nr.gl.CreateShader(kind);
    NRint ok = 0;
    if(!sh) return 0;
    nr.gl.ShaderSource(sh, 1, &src, 0);
    nr.gl.CompileShader(sh);
    nr.gl.GetShaderiv(sh, NR_COMPILE_STATUS, &ok);
    if(!ok){ nr.gl.DeleteShader(sh); return 0; }
    return sh;
}

/* Fullscreen quad in NDC, uv pre-flipped for top-down input. */
static const NRfloat nr_quad[6][4] = {
    { -1.0f,  1.0f, 0.0f, 0.0f }, { 1.0f,  1.0f, 1.0f, 0.0f }, { 1.0f, -1.0f, 1.0f, 1.0f },
    { -1.0f,  1.0f, 0.0f, 0.0f }, { 1.0f, -1.0f, 1.0f, 1.0f }, { -1.0f, -1.0f, 0.0f, 1.0f },
};

/* Build program/VAO/VBO/texture in whatever context is current. Dead names
 * from a destroyed context are abandoned, never deleted -- glDelete on a
 * recreated context could hit the game's own objects that reused the
 * numbers (combat_roster's documented reasoning). */
static int nr_build(NRctx *c){
    NRuint vs, fs;
    NRint ok = 0;
    NRint prev_vao = 0, prev_vbo = 0;
    vs = nr_compile(NR_VERTEX_SHADER, nr_vs);
    if(!vs) return 0;
    fs = nr_compile(NR_FRAGMENT_SHADER, nr_fs);
    if(!fs){ nr.gl.DeleteShader(vs); return 0; }
    c->prog = nr.gl.CreateProgram();
    nr.gl.AttachShader(c->prog, vs);
    nr.gl.AttachShader(c->prog, fs);
    nr.gl.BindAttribLocation(c->prog, 0, "aPos");
    nr.gl.BindAttribLocation(c->prog, 1, "aUV");
    nr.gl.LinkProgram(c->prog);
    nr.gl.DeleteShader(vs);
    nr.gl.DeleteShader(fs);
    nr.gl.GetProgramiv(c->prog, NR_LINK_STATUS, &ok);
    if(!ok){ c->prog = 0; return 0; }
    c->u_tex = nr.gl.GetUniformLocation(c->prog, "uTex");

    nr.gl.GetIntegerv(NR_VERTEX_ARRAY_BINDING, &prev_vao);
    nr.gl.GetIntegerv(NR_ARRAY_BUFFER_BINDING, &prev_vbo);
    nr.gl.GenVertexArrays(1, &c->vao);
    nr.gl.GenBuffers(1, &c->vbo);
    nr.gl.BindVertexArray(c->vao);
    nr.gl.BindBuffer(NR_ARRAY_BUFFER, c->vbo);
    nr.gl.BufferData(NR_ARRAY_BUFFER, sizeof nr_quad, nr_quad, NR_STATIC_DRAW);
    nr.gl.EnableVertexAttribArray(0);
    nr.gl.VertexAttribPointer(0, 2, NR_FLOAT, 0, 4 * sizeof(NRfloat), (const void*)0);
    nr.gl.EnableVertexAttribArray(1);
    nr.gl.VertexAttribPointer(1, 2, NR_FLOAT, 0, 4 * sizeof(NRfloat), (const void*)(2 * sizeof(NRfloat)));
    nr.gl.BindVertexArray((NRuint)prev_vao);
    nr.gl.BindBuffer(NR_ARRAY_BUFFER, (NRuint)prev_vbo);

    nr.gl.GenTextures(1, &c->tex);
    c->built = 1;
    return 1;
}

/* The object set for the CURRENT context, building it on first use. If the
 * game recreated its context (resolution change) the old names are dead
 * weight; a new set is built and, once a slot's program no longer exists,
 * the slot is reused. */
static NRctx *nr_ctx_current(void){
    static NRfn_wglcc wcc;
    NRhglrc cur;
    int i, slot = -1;
    if(!wcc){
        HMODULE ogl = GetModuleHandleA("opengl32.dll");
        if(ogl) wcc = (NRfn_wglcc)GetProcAddress(ogl, "wglGetCurrentContext");
        if(!wcc) return 0;
    }
    cur = wcc();
    if(!cur) return 0;
    for(i = 0; i < NR_MAX_CTX; i++){
        if(nr.ctx[i].owner == cur){
            if(nr.ctx[i].built && nr.gl.IsProgram(nr.ctx[i].prog)) return &nr.ctx[i];
            nr.ctx[i].built = 0;
            if(nr_build(&nr.ctx[i])) return &nr.ctx[i];
            return 0;
        }
    }
    /* Context not seen before: take a free slot, else one whose objects
     * already died with their context. */
    for(i = 0; i < NR_MAX_CTX && slot < 0; i++)
        if(!nr.ctx[i].owner) slot = i;
    if(slot < 0)
        for(i = 0; i < NR_MAX_CTX; i++)
            if(!nr.gl.IsProgram(nr.ctx[i].prog)){ slot = i; break; }
    if(slot < 0) return 0;    /* four live contexts at once: give up */
    memset(&nr.ctx[slot], 0, sizeof nr.ctx[slot]);
    nr.ctx[slot].owner = cur;
    if(!nr_build(&nr.ctx[slot])){ nr.ctx[slot].owner = 0; return 0; }
    return &nr.ctx[slot];
}

/* Snapshot every piece of GL state the draw touches. */
static void nr_save(NRsave *s){
    int i;
    s->blend_en   = nr.gl.IsEnabled(NR_BLEND);
    s->depth_en   = nr.gl.IsEnabled(NR_DEPTH_TEST);
    s->cull_en    = nr.gl.IsEnabled(NR_CULL_FACE);
    s->scissor_en = nr.gl.IsEnabled(NR_SCISSOR_TEST);
    nr.gl.GetIntegerv(NR_BLEND_SRC, &s->blend_src);
    nr.gl.GetIntegerv(NR_BLEND_DST, &s->blend_dst);
    for(i = 0; i < 8; i++) nr.gl.GetIntegerv(nr_unpack_en[i], &s->unpack[i]);
    nr.gl.GetIntegerv(NR_CURRENT_PROGRAM, &s->prog);
    nr.gl.GetIntegerv(NR_VERTEX_ARRAY_BINDING, &s->vao);
    nr.gl.GetIntegerv(NR_ARRAY_BUFFER_BINDING, &s->vbo);
    nr.gl.GetIntegerv(NR_DRAW_FRAMEBUFFER_BINDING, &s->draw_fb);
    nr.gl.GetIntegerv(NR_READ_FRAMEBUFFER_BINDING, &s->read_fb);
    nr.gl.GetIntegerv(NR_PIXEL_UNPACK_BINDING, &s->unpack_pbo);
    nr.gl.GetIntegerv(0x80CB,&s->src_a);nr.gl.GetIntegerv(0x80CA,&s->dst_a);
    nr.gl.GetIntegerv(0x8009,&s->eq_rgb);nr.gl.GetIntegerv(0x883D,&s->eq_a);
    nr.gl.GetIntegerv(NR_ACTIVE_TEXTURE, &s->active_tex);
    nr.gl.ActiveTexture(NR_TEXTURE0);
    nr.gl.GetIntegerv(NR_TEXTURE_BINDING_2D, &s->tex);
}

/* Hand every piece back exactly as found. */
static void nr_restore(const NRsave *s){
    int i;
    nr.gl.UseProgram((NRuint)s->prog);
    nr.gl.BindVertexArray((NRuint)s->vao);
    nr.gl.BindBuffer(NR_ARRAY_BUFFER, (NRuint)s->vbo);
    nr.gl.BindFramebuffer(NR_DRAW_FRAMEBUFFER, (NRuint)s->draw_fb);
    nr.gl.BindFramebuffer(NR_READ_FRAMEBUFFER, (NRuint)s->read_fb);
    nr.gl.BindBuffer(NR_PIXEL_UNPACK_BUFFER, (NRuint)s->unpack_pbo);
    for(i = 0; i < 8; i++)
        if(s->unpack[i] != nr_unpack_def[i]) nr.gl.PixelStorei(nr_unpack_en[i], s->unpack[i]);
    nr.gl.BindTexture(NR_TEXTURE_2D, (NRuint)s->tex);
    nr.gl.ActiveTexture((NRenum)s->active_tex);
    nr.gl.BlendFuncSeparate(s->blend_src,s->blend_dst,s->src_a,s->dst_a);
    nr.gl.BlendEquationSeparate(s->eq_rgb,s->eq_a);
    if(s->blend_en) nr.gl.Enable(NR_BLEND); else nr.gl.Disable(NR_BLEND);
    if(s->depth_en) nr.gl.Enable(NR_DEPTH_TEST); else nr.gl.Disable(NR_DEPTH_TEST);
    if(s->cull_en) nr.gl.Enable(NR_CULL_FACE); else nr.gl.Disable(NR_CULL_FACE);
    if(s->scissor_en) nr.gl.Enable(NR_SCISSOR_TEST); else nr.gl.Disable(NR_SCISSOR_TEST);
}

/* One frame of overlay: maybe upload pixels, then the fullscreen quad into
 * the default framebuffer, every touched state restored exactly. */
static void nr_draw(void){
    NRint vp[4] = { 0, 0, 0, 0 };
    const unsigned char *px;
    unsigned rev;
    int need_upload;
    NRctx *c;
    NRsave s;
    int i;

    if(!nr.gl_ok){
        nr.gl_ok = nr_resolve_gl();
        if(!nr.gl_ok){ InterlockedExchange(&nr.dead, 1); return; }
    }
    c = nr_ctx_current();
    if(!c || !c->built) return;

    /* The drawable IS the viewport the game already set -- by definition it
     * is what this frame was rendered through, and letterboxing is honoured
     * for free because the quad is drawn through that same viewport. */
    nr.gl.GetIntegerv(NR_VIEWPORT, vp);
    if(vp[2] <= 0 || vp[3] <= 0) return;

    px = native_pixels(vp[2], vp[3]);
    if(!px) return;
    rev = native_revision;
    /* One bounds check on the whole frame: a garbage pointer must never
     * reach the driver. Overflow-safe size arithmetic. */
    if((uintptr_t)px < 0x10000 ||
       !nr_readable((uintptr_t)px, (size_t)vp[2] * (size_t)vp[3] * 4u)) return;

    nr_save(&s);

    /* Upload only when the content actually changed: same revision, same
     * size and live texels means the texture already holds this frame. */
    need_upload = !c->have_texels || c->rev != rev || c->tex_w != vp[2] || c->tex_h != vp[3];
    if(need_upload){
        /* Neutral unpack state first -- the PBO-offset trap and the
         * shear-by-stale-row-length trap are both silent otherwise. */
        if(s.unpack_pbo) nr.gl.BindBuffer(NR_PIXEL_UNPACK_BUFFER, 0);
        for(i = 0; i < 8; i++)
            if(s.unpack[i] != nr_unpack_def[i]) nr.gl.PixelStorei(nr_unpack_en[i], nr_unpack_def[i]);
        nr.gl.BindTexture(NR_TEXTURE_2D, c->tex);
#ifdef CRYO_DIRTY_REGION
        if(c->have_texels&&c->tex_w==vp[2]&&c->tex_h==vp[3]&&c->rev+1==rev&&!IsRectEmpty(&dirty_rect)){
            RECT q=dirty_rect;
            nr.gl.PixelStorei(NR_UNPACK_ROW_LENGTH,vp[2]);
            glTexSubImage2D(GL_TEXTURE_2D,0,q.left,q.top,q.right-q.left,q.bottom-q.top,NR_BGRA,GL_UNSIGNED_BYTE,px+4*(q.top*vp[2]+q.left));
            nr.gl.PixelStorei(NR_UNPACK_ROW_LENGTH,0);
        }else
#endif
        if(c->have_texels&&c->tex_w==vp[2]&&c->tex_h==vp[3])glTexSubImage2D(GL_TEXTURE_2D,0,0,0,vp[2],vp[3],NR_BGRA,GL_UNSIGNED_BYTE,px);
        else nr.gl.TexImage2D(NR_TEXTURE_2D, 0, NR_RGBA, vp[2], vp[3], 0,
                         NR_BGRA, NR_UNSIGNED_BYTE, px);
        nr.gl.TexParameteri(NR_TEXTURE_2D, NR_TEXTURE_MIN_FILTER, NR_LINEAR);
        nr.gl.TexParameteri(NR_TEXTURE_2D, NR_TEXTURE_MAG_FILTER, NR_LINEAR);
        nr.gl.TexParameteri(NR_TEXTURE_2D, NR_TEXTURE_WRAP_S, NR_CLAMP_TO_EDGE);
        nr.gl.TexParameteri(NR_TEXTURE_2D, NR_TEXTURE_WRAP_T, NR_CLAMP_TO_EDGE);
        c->tex_w = vp[2]; c->tex_h = vp[3];
        c->rev = rev;
        c->have_texels = 1;
    }

    nr.gl.BindFramebuffer(NR_DRAW_FRAMEBUFFER, 0);
    nr.gl.BindFramebuffer(NR_READ_FRAMEBUFFER, 0);
    if(s.depth_en)   nr.gl.Disable(NR_DEPTH_TEST);
    if(s.cull_en)    nr.gl.Disable(NR_CULL_FACE);
    if(s.scissor_en) nr.gl.Disable(NR_SCISSOR_TEST);
    nr.gl.Enable(NR_BLEND);
    nr.gl.BlendEquationSeparate(0x8006,0x8006);
    nr.gl.BlendFunc(NR_ONE, NR_ONE_MINUS_SRC_ALPHA);   /* premultiplied */
    nr.gl.UseProgram(c->prog);
    if(c->u_tex >= 0) nr.gl.Uniform1i(c->u_tex, 0);
    nr.gl.ActiveTexture(NR_TEXTURE0);
    nr.gl.BindTexture(NR_TEXTURE_2D, c->tex);
    nr.gl.BindVertexArray(c->vao);
    nr.gl.DrawArrays(NR_TRIANGLES, 0, 6);

    nr_restore(&s);
}

/* The replacement SDL_GL_SwapWindow. Draw first, THEN hand the frame to the
 * implementation we displaced -- after that call the buffer we drew into
 * has been presented and reused, so there is no "after" to draw in. */
static int __cdecl nr_swap_detour(void *window){
    if(!nr.dead){

        nr_draw();
    }
    return nr.prev ? nr.prev(window) : 0;
}

/* Install or retry the install. Safe to call again from any game-thread
 * tick: a no-op once installed, cheap before SDL is ready. */
static int native_retry_install(void){
    void *cur;
    DWORD old_prot = 0;
    if(!nr.base || !nr.slot) return 0;
    if(nr.installed) return 1;
    if(nr.dead) return 0;
    if(!nr_readable((uintptr_t)nr.slot, sizeof(void*))) return 0;
    memcpy(&cur, nr.slot, sizeof cur);
    if(!cur || !nr_executable((uintptr_t)cur)) return 0;
    if(nr_points_to_default_stub((const uint8_t*)cur)) return 0;  /* SDL not up yet */
    /* .data is already writable -- it is the indirection SDL_DYNAPI exists
     * to provide -- but ask for write access anyway rather than depending on
     * a section flag staying what it is today (mgmp's discipline). */
    if(!VirtualProtect(nr.slot, sizeof(void*), PAGE_READWRITE, &old_prot)) return 0;
    nr.prev = (NRfn_swap)cur;
    void *prior=InterlockedCompareExchangePointer(nr.slot,(void*)&nr_swap_detour,cur);
    VirtualProtect(nr.slot, sizeof(void*), old_prot, &old_prot);
    if(prior!=cur)return 0;
    nr.installed = 1;
    return 1;
}

/* Entry point. game_base is the HMODULE of Mewgenics.exe (mj.GetGameBase()).
 * Returns 1 when the swap hook is installed, 0 when it could not be --
 * evidence-bearing failures only, no guessing: a non-executable or
 * still-stub slot means the build or the timing is not the one this RVA was
 * verified against, and native_retry_install() retries at no cost. */
static int native_start(uintptr_t game_base){
    IMAGE_DOS_HEADER *dos;
    IMAGE_NT_HEADERS64 *nt;

    if(!game_base || !nr_readable(game_base, 0x1000)) return 0;
    dos = (IMAGE_DOS_HEADER*)game_base;
    if(dos->e_magic != IMAGE_DOS_SIGNATURE) return 0;
    if((uintptr_t)dos->e_lfanew > 0x100000) return 0;
    nt = (IMAGE_NT_HEADERS64*)(game_base + dos->e_lfanew);
    if(!nr_readable((uintptr_t)nt, sizeof *nt) || nt->Signature != IMAGE_NT_SIGNATURE) return 0;
    /* The slot RVA was verified against exactly one build; refuse others
     * rather than writing a pointer into the wrong .data. */
    if(nt->OptionalHeader.SizeOfImage != 0x1574000u) return 0;

    nr.base = game_base;
    nr.slot = (void**)(game_base + NR_RVA_SDL_SWAP_SLOT);

    return native_retry_install();
}

#endif /* NATIVE_RENDER_H */
