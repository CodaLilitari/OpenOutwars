#ifndef OW_GL3_LOADER_H
#define OW_GL3_LOADER_H

/* Self-contained OpenGL 3.3 Core / OpenGL ES 3.0 function loader populated via
 * SDL_GL_GetProcAddress (no GLEW/GLAD/system GL header version conflicts). */

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(_WIN32)
#  define OW_GL_APIENTRY __stdcall
#else
#  define OW_GL_APIENTRY
#endif

typedef unsigned int   OWGLenum;
typedef unsigned char  OWGLboolean;
typedef unsigned int   OWGLbitfield;
typedef int            OWGLint;
typedef int            OWGLsizei;
typedef unsigned int   OWGLuint;
typedef float          OWGLfloat;
typedef char           OWGLchar;
typedef ptrdiff_t      OWGLintptr;
typedef ptrdiff_t      OWGLsizeiptr;

/* Core GL 3.3 / ES 3.0 constants */
#define OW_GL_FALSE                      0
#define OW_GL_TRUE                       1
#define OW_GL_NO_ERROR                   0
#define OW_GL_DEPTH_BUFFER_BIT           0x00000100u
#define OW_GL_COLOR_BUFFER_BIT           0x00004000u

#define OW_GL_LINES                      0x0001u
#define OW_GL_TRIANGLES                  0x0004u

#define OW_GL_LESS                       0x0201u
#define OW_GL_LEQUAL                     0x0203u
#define OW_GL_ZERO                       0u
#define OW_GL_ONE                        1u
#define OW_GL_SRC_ALPHA                  0x0302u
#define OW_GL_ONE_MINUS_SRC_ALPHA        0x0303u

#define OW_GL_CULL_FACE                  0x0B44u
#define OW_GL_DEPTH_TEST                 0x0B71u
#define OW_GL_BLEND                      0x0BE2u
#define OW_GL_SAMPLE_ALPHA_TO_COVERAGE   0x809Eu
#define OW_GL_SCISSOR_TEST               0x0C11u
#define OW_GL_UNPACK_ALIGNMENT           0x0CF5u
#define OW_GL_PACK_ALIGNMENT             0x0D05u

#define OW_GL_TEXTURE_2D                 0x0DE1u
#define OW_GL_UNSIGNED_BYTE              0x1401u
#define OW_GL_UNSIGNED_INT               0x1405u
#define OW_GL_FLOAT                      0x1406u

#define OW_GL_RGBA                       0x1908u
#define OW_GL_RGBA8                      0x8058u
#define OW_GL_DEPTH_COMPONENT16          0x81A5u
#define OW_GL_DEPTH_COMPONENT24          0x81A6u

#define OW_GL_VENDOR                     0x1F00u
#define OW_GL_RENDERER                   0x1F01u
#define OW_GL_VERSION                    0x1F02u
#define OW_GL_EXTENSIONS                 0x1F03u
#define OW_GL_SHADING_LANGUAGE_VERSION   0x8B8Cu
#define OW_GL_NUM_EXTENSIONS             0x821Du

#define OW_GL_NEAREST                    0x2600u
#define OW_GL_LINEAR                     0x2601u
#define OW_GL_NEAREST_MIPMAP_NEAREST     0x2700u
#define OW_GL_LINEAR_MIPMAP_LINEAR       0x2703u
#define OW_GL_TEXTURE_MAG_FILTER         0x2800u
#define OW_GL_TEXTURE_MIN_FILTER         0x2801u
#define OW_GL_TEXTURE_WRAP_S             0x2802u
#define OW_GL_TEXTURE_WRAP_T             0x2803u
#define OW_GL_REPEAT                     0x2901u
#define OW_GL_CLAMP_TO_EDGE              0x812Fu

#define OW_GL_TEXTURE0                   0x84C0u
#define OW_GL_TEXTURE_MAX_ANISOTROPY_EXT 0x84FEu
#define OW_GL_MAX_TEXTURE_MAX_ANISO_EXT  0x84FFu
#define OW_GL_MAX_SAMPLES                0x8D57u

#define OW_GL_ARRAY_BUFFER               0x8892u
#define OW_GL_ELEMENT_ARRAY_BUFFER       0x8893u
#define OW_GL_DYNAMIC_DRAW               0x88E8u
#define OW_GL_STATIC_DRAW                0x88E4u

#define OW_GL_FRAGMENT_SHADER            0x8B30u
#define OW_GL_VERTEX_SHADER              0x8B31u
#define OW_GL_COMPILE_STATUS             0x8B81u
#define OW_GL_LINK_STATUS                0x8B82u
#define OW_GL_INFO_LOG_LENGTH            0x8B84u

#define OW_GL_FRAMEBUFFER                0x8D40u
#define OW_GL_READ_FRAMEBUFFER           0x8CA8u
#define OW_GL_DRAW_FRAMEBUFFER           0x8CA9u
#define OW_GL_RENDERBUFFER               0x8D41u
#define OW_GL_COLOR_ATTACHMENT0          0x8CE0u
#define OW_GL_DEPTH_ATTACHMENT           0x8D00u
#define OW_GL_FRAMEBUFFER_COMPLETE       0x8CD5u

typedef struct ow_gl3_procs {
    OWGLenum (OW_GL_APIENTRY *GetError)(void);
    const unsigned char *(OW_GL_APIENTRY *GetString)(OWGLenum name);
    const unsigned char *(OW_GL_APIENTRY *GetStringi)(OWGLenum name, OWGLuint index);
    void (OW_GL_APIENTRY *GetIntegerv)(OWGLenum pname, OWGLint *data);
    void (OW_GL_APIENTRY *GetFloatv)(OWGLenum pname, OWGLfloat *data);

    void (OW_GL_APIENTRY *Enable)(OWGLenum cap);
    void (OW_GL_APIENTRY *Disable)(OWGLenum cap);
    void (OW_GL_APIENTRY *DepthFunc)(OWGLenum func);
    void (OW_GL_APIENTRY *DepthMask)(OWGLboolean flag);
    void (OW_GL_APIENTRY *BlendFunc)(OWGLenum sfactor, OWGLenum dfactor);
    void (OW_GL_APIENTRY *Viewport)(OWGLint x, OWGLint y, OWGLsizei w, OWGLsizei h);
    void (OW_GL_APIENTRY *ClearColor)(OWGLfloat r, OWGLfloat g, OWGLfloat b, OWGLfloat a);
    void (OW_GL_APIENTRY *Clear)(OWGLbitfield mask);
    void (OW_GL_APIENTRY *PixelStorei)(OWGLenum pname, OWGLint param);
    void (OW_GL_APIENTRY *ReadPixels)(OWGLint x, OWGLint y, OWGLsizei w, OWGLsizei h,
                                      OWGLenum format, OWGLenum type, void *pixels);

    void (OW_GL_APIENTRY *GenTextures)(OWGLsizei n, OWGLuint *textures);
    void (OW_GL_APIENTRY *DeleteTextures)(OWGLsizei n, const OWGLuint *textures);
    void (OW_GL_APIENTRY *ActiveTexture)(OWGLenum texture);
    void (OW_GL_APIENTRY *BindTexture)(OWGLenum target, OWGLuint texture);
    void (OW_GL_APIENTRY *TexParameteri)(OWGLenum target, OWGLenum pname, OWGLint param);
    void (OW_GL_APIENTRY *TexParameterf)(OWGLenum target, OWGLenum pname, OWGLfloat param);
    void (OW_GL_APIENTRY *TexImage2D)(OWGLenum target, OWGLint level, OWGLint internalformat,
                                      OWGLsizei w, OWGLsizei h, OWGLint border,
                                      OWGLenum format, OWGLenum type, const void *data);
    void (OW_GL_APIENTRY *GenerateMipmap)(OWGLenum target);

    void (OW_GL_APIENTRY *GenVertexArrays)(OWGLsizei n, OWGLuint *arrays);
    void (OW_GL_APIENTRY *DeleteVertexArrays)(OWGLsizei n, const OWGLuint *arrays);
    void (OW_GL_APIENTRY *BindVertexArray)(OWGLuint array);

    void (OW_GL_APIENTRY *GenBuffers)(OWGLsizei n, OWGLuint *buffers);
    void (OW_GL_APIENTRY *DeleteBuffers)(OWGLsizei n, const OWGLuint *buffers);
    void (OW_GL_APIENTRY *BindBuffer)(OWGLenum target, OWGLuint buffer);
    void (OW_GL_APIENTRY *BufferData)(OWGLenum target, OWGLsizeiptr size,
                                      const void *data, OWGLenum usage);
    void (OW_GL_APIENTRY *EnableVertexAttribArray)(OWGLuint index);
    void (OW_GL_APIENTRY *VertexAttribPointer)(OWGLuint index, OWGLint size, OWGLenum type,
                                               OWGLboolean normalized, OWGLsizei stride,
                                               const void *pointer);
    void (OW_GL_APIENTRY *DrawElements)(OWGLenum mode, OWGLsizei count, OWGLenum type,
                                        const void *indices);
    void (OW_GL_APIENTRY *DrawArrays)(OWGLenum mode, OWGLint first, OWGLsizei count);

    OWGLuint (OW_GL_APIENTRY *CreateShader)(OWGLenum type);
    void (OW_GL_APIENTRY *DeleteShader)(OWGLuint shader);
    void (OW_GL_APIENTRY *ShaderSource)(OWGLuint shader, OWGLsizei count,
                                        const OWGLchar *const *string, const OWGLint *length);
    void (OW_GL_APIENTRY *CompileShader)(OWGLuint shader);
    void (OW_GL_APIENTRY *GetShaderiv)(OWGLuint shader, OWGLenum pname, OWGLint *params);
    void (OW_GL_APIENTRY *GetShaderInfoLog)(OWGLuint shader, OWGLsizei maxLength,
                                            OWGLsizei *length, OWGLchar *infoLog);

    OWGLuint (OW_GL_APIENTRY *CreateProgram)(void);
    void (OW_GL_APIENTRY *DeleteProgram)(OWGLuint program);
    void (OW_GL_APIENTRY *AttachShader)(OWGLuint program, OWGLuint shader);
    void (OW_GL_APIENTRY *LinkProgram)(OWGLuint program);
    void (OW_GL_APIENTRY *GetProgramiv)(OWGLuint program, OWGLenum pname, OWGLint *params);
    void (OW_GL_APIENTRY *GetProgramInfoLog)(OWGLuint program, OWGLsizei maxLength,
                                             OWGLsizei *length, OWGLchar *infoLog);
    void (OW_GL_APIENTRY *UseProgram)(OWGLuint program);
    OWGLint (OW_GL_APIENTRY *GetUniformLocation)(OWGLuint program, const OWGLchar *name);
    void (OW_GL_APIENTRY *Uniform1i)(OWGLint loc, OWGLint v0);
    void (OW_GL_APIENTRY *Uniform1f)(OWGLint loc, OWGLfloat v0);
    void (OW_GL_APIENTRY *Uniform2f)(OWGLint loc, OWGLfloat v0, OWGLfloat v1);
    void (OW_GL_APIENTRY *Uniform3f)(OWGLint loc, OWGLfloat v0, OWGLfloat v1, OWGLfloat v2);
    void (OW_GL_APIENTRY *UniformMatrix4fv)(OWGLint loc, OWGLsizei count,
                                            OWGLboolean transpose, const OWGLfloat *value);

    void (OW_GL_APIENTRY *GenFramebuffers)(OWGLsizei n, OWGLuint *framebuffers);
    void (OW_GL_APIENTRY *DeleteFramebuffers)(OWGLsizei n, const OWGLuint *framebuffers);
    void (OW_GL_APIENTRY *BindFramebuffer)(OWGLenum target, OWGLuint framebuffer);
    void (OW_GL_APIENTRY *FramebufferTexture2D)(OWGLenum target, OWGLenum attachment,
                                                OWGLenum textarget, OWGLuint texture, OWGLint level);
    void (OW_GL_APIENTRY *FramebufferRenderbuffer)(OWGLenum target, OWGLenum attachment,
                                                   OWGLenum rbtarget, OWGLuint rb);
    OWGLenum (OW_GL_APIENTRY *CheckFramebufferStatus)(OWGLenum target);
    void (OW_GL_APIENTRY *BlitFramebuffer)(OWGLint srcX0, OWGLint srcY0, OWGLint srcX1, OWGLint srcY1,
                                           OWGLint dstX0, OWGLint dstY0, OWGLint dstX1, OWGLint dstY1,
                                           OWGLbitfield mask, OWGLenum filter);

    void (OW_GL_APIENTRY *GenRenderbuffers)(OWGLsizei n, OWGLuint *renderbuffers);
    void (OW_GL_APIENTRY *DeleteRenderbuffers)(OWGLsizei n, const OWGLuint *renderbuffers);
    void (OW_GL_APIENTRY *BindRenderbuffer)(OWGLenum target, OWGLuint renderbuffer);
    void (OW_GL_APIENTRY *RenderbufferStorage)(OWGLenum target, OWGLenum internalformat,
                                               OWGLsizei w, OWGLsizei h);
    void (OW_GL_APIENTRY *RenderbufferStorageMultisample)(OWGLenum target, OWGLsizei samples,
                                                          OWGLenum internalformat,
                                                          OWGLsizei w, OWGLsizei h);

    /* Queried capabilities */
    int       has_anisotropy;
    OWGLfloat max_anisotropy;
    OWGLint   max_msaa_samples;
} ow_gl3_procs;

/* Load all GL 3.3 Core / ES 3.0 entrypoints from active SDL3 GL context. */
int ow_gl3_load_procs(ow_gl3_procs *gl);

#ifdef __cplusplus
}
#endif

#endif /* OW_GL3_LOADER_H */
