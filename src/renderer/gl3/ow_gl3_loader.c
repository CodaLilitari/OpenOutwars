#include "renderer/gl3/ow_gl3_loader.h"
#include "platform/ow_platform.h"

#include <string.h>

static int load_proc_ptr(void *dst_fn_ptr, const char *name)
{
    void *p = ow_window_get_gl_proc(name);
    if (p == NULL) {
        return 0;
    }
    memcpy(dst_fn_ptr, &p, sizeof(p));
    return 1;
}

#define OW_LOAD_GL(field, name) do { \
    if (!load_proc_ptr(&gl->field, name)) { \
        return -1; \
    } \
} while (0)

int ow_gl3_load_procs(ow_gl3_procs *gl)
{
    OWGLint num_ext = 0;
    OWGLint i;

    if (gl == NULL) {
        return -1;
    }
    memset(gl, 0, sizeof(*gl));

    OW_LOAD_GL(GetError,                      "glGetError");
    OW_LOAD_GL(GetString,                     "glGetString");
    OW_LOAD_GL(GetStringi,                    "glGetStringi");
    OW_LOAD_GL(GetIntegerv,                   "glGetIntegerv");
    OW_LOAD_GL(GetFloatv,                     "glGetFloatv");

    OW_LOAD_GL(Enable,                        "glEnable");
    OW_LOAD_GL(Disable,                       "glDisable");
    OW_LOAD_GL(DepthFunc,                     "glDepthFunc");
    OW_LOAD_GL(DepthMask,                     "glDepthMask");
    OW_LOAD_GL(BlendFunc,                     "glBlendFunc");
    OW_LOAD_GL(Viewport,                      "glViewport");
    OW_LOAD_GL(ClearColor,                    "glClearColor");
    OW_LOAD_GL(Clear,                         "glClear");
    OW_LOAD_GL(PixelStorei,                   "glPixelStorei");
    OW_LOAD_GL(ReadPixels,                    "glReadPixels");

    OW_LOAD_GL(GenTextures,                   "glGenTextures");
    OW_LOAD_GL(DeleteTextures,                "glDeleteTextures");
    OW_LOAD_GL(ActiveTexture,                 "glActiveTexture");
    OW_LOAD_GL(BindTexture,                   "glBindTexture");
    OW_LOAD_GL(TexParameteri,                 "glTexParameteri");
    OW_LOAD_GL(TexParameterf,                 "glTexParameterf");
    OW_LOAD_GL(TexImage2D,                    "glTexImage2D");
    OW_LOAD_GL(GenerateMipmap,                "glGenerateMipmap");

    OW_LOAD_GL(GenVertexArrays,               "glGenVertexArrays");
    OW_LOAD_GL(DeleteVertexArrays,            "glDeleteVertexArrays");
    OW_LOAD_GL(BindVertexArray,               "glBindVertexArray");

    OW_LOAD_GL(GenBuffers,                    "glGenBuffers");
    OW_LOAD_GL(DeleteBuffers,                 "glDeleteBuffers");
    OW_LOAD_GL(BindBuffer,                    "glBindBuffer");
    OW_LOAD_GL(BufferData,                    "glBufferData");
    OW_LOAD_GL(EnableVertexAttribArray,       "glEnableVertexAttribArray");
    OW_LOAD_GL(VertexAttribPointer,           "glVertexAttribPointer");
    OW_LOAD_GL(DrawElements,                  "glDrawElements");
    OW_LOAD_GL(DrawArrays,                    "glDrawArrays");

    OW_LOAD_GL(CreateShader,                  "glCreateShader");
    OW_LOAD_GL(DeleteShader,                  "glDeleteShader");
    OW_LOAD_GL(ShaderSource,                  "glShaderSource");
    OW_LOAD_GL(CompileShader,                 "glCompileShader");
    OW_LOAD_GL(GetShaderiv,                   "glGetShaderiv");
    OW_LOAD_GL(GetShaderInfoLog,              "glGetShaderInfoLog");

    OW_LOAD_GL(CreateProgram,                 "glCreateProgram");
    OW_LOAD_GL(DeleteProgram,                 "glDeleteProgram");
    OW_LOAD_GL(AttachShader,                  "glAttachShader");
    OW_LOAD_GL(LinkProgram,                   "glLinkProgram");
    OW_LOAD_GL(GetProgramiv,                  "glGetProgramiv");
    OW_LOAD_GL(GetProgramInfoLog,             "glGetProgramInfoLog");
    OW_LOAD_GL(UseProgram,                    "glUseProgram");
    OW_LOAD_GL(GetUniformLocation,            "glGetUniformLocation");
    OW_LOAD_GL(Uniform1i,                     "glUniform1i");
    OW_LOAD_GL(Uniform1f,                     "glUniform1f");
    OW_LOAD_GL(Uniform2f,                     "glUniform2f");
    OW_LOAD_GL(Uniform3f,                     "glUniform3f");
    OW_LOAD_GL(UniformMatrix4fv,              "glUniformMatrix4fv");

    OW_LOAD_GL(GenFramebuffers,               "glGenFramebuffers");
    OW_LOAD_GL(DeleteFramebuffers,            "glDeleteFramebuffers");
    OW_LOAD_GL(BindFramebuffer,               "glBindFramebuffer");
    OW_LOAD_GL(FramebufferTexture2D,          "glFramebufferTexture2D");
    OW_LOAD_GL(FramebufferRenderbuffer,       "glFramebufferRenderbuffer");
    OW_LOAD_GL(CheckFramebufferStatus,        "glCheckFramebufferStatus");
    OW_LOAD_GL(BlitFramebuffer,               "glBlitFramebuffer");

    OW_LOAD_GL(GenRenderbuffers,              "glGenRenderbuffers");
    OW_LOAD_GL(DeleteRenderbuffers,           "glDeleteRenderbuffers");
    OW_LOAD_GL(BindRenderbuffer,              "glBindRenderbuffer");
    OW_LOAD_GL(RenderbufferStorage,           "glRenderbufferStorage");
    OW_LOAD_GL(RenderbufferStorageMultisample,"glRenderbufferStorageMultisample");

    /* Query optional anisotropy & MSAA capabilities safely in Core profile. */
    gl->max_anisotropy = 1.0f;
    gl->GetIntegerv(OW_GL_MAX_SAMPLES, &gl->max_msaa_samples);
    gl->GetIntegerv(OW_GL_NUM_EXTENSIONS, &num_ext);
    for (i = 0; i < num_ext; i++) {
        const char *ext = (const char *)gl->GetStringi(OW_GL_EXTENSIONS, (OWGLuint)i);
        if (ext != NULL &&
            (strcmp(ext, "GL_EXT_texture_filter_anisotropic") == 0 ||
             strcmp(ext, "GL_ARB_texture_filter_anisotropic") == 0)) {
            gl->has_anisotropy = 1;
            gl->GetFloatv(OW_GL_MAX_TEXTURE_MAX_ANISO_EXT, &gl->max_anisotropy);
            if (gl->max_anisotropy < 1.0f) {
                gl->max_anisotropy = 1.0f;
            }
            break;
        }
    }

    return 0;
}
