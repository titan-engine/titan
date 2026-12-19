#include "text.h"
#include <SDL2/SDL_opengl.h>
#include <SDL2/SDL_video.h>
#include <stdio.h>
#include <stdlib.h>

// Keep only context-owned GL entry points and data across hot reloads. Like
// Window, this layout is covered by ENGINE_STATE_VERSION.
enum { VERTICES = 6 * 512 };
struct TextBuffer {
  Vec2 vertices[VERTICES];
  GLuint program, vbo;
  PFNGLCREATESHADERPROC CreateShader;
  PFNGLSHADERSOURCEPROC ShaderSource;
  PFNGLCOMPILESHADERPROC CompileShader;
  PFNGLGETSHADERIVPROC GetShaderiv;
  PFNGLGETSHADERINFOLOGPROC GetShaderInfoLog;
  PFNGLDELETESHADERPROC DeleteShader;
  PFNGLCREATEPROGRAMPROC CreateProgram;
  PFNGLATTACHSHADERPROC AttachShader;
  PFNGLBINDATTRIBLOCATIONPROC BindAttribLocation;
  PFNGLLINKPROGRAMPROC LinkProgram;
  PFNGLGETPROGRAMIVPROC GetProgramiv;
  PFNGLGETPROGRAMINFOLOGPROC GetProgramInfoLog;
  PFNGLUSEPROGRAMPROC UseProgram;
  PFNGLDELETEPROGRAMPROC DeleteProgram;
  PFNGLGENBUFFERSPROC GenBuffers;
  PFNGLBINDBUFFERPROC BindBuffer;
  PFNGLBUFFERDATAPROC BufferData;
  PFNGLGETBUFFERPARAMETERIVPROC GetBufferParameteriv;
  PFNGLBUFFERSUBDATAPROC BufferSubData;
  PFNGLDELETEBUFFERSPROC DeleteBuffers;
  PFNGLENABLEVERTEXATTRIBARRAYPROC EnableVertexAttribArray;
  PFNGLVERTEXATTRIBPOINTERPROC VertexAttribPointer;
};

static int attach(TextBuffer *b, GLenum stage, const char *source) {
  GLuint shader = b->CreateShader(stage);
  if (!shader)
    return 0;
  b->ShaderSource(shader, 1, &source, NULL);
  b->CompileShader(shader);
  GLint ok = 0;
  b->GetShaderiv(shader, GL_COMPILE_STATUS, &ok);
  if (ok) {
    b->AttachShader(b->program, shader);
  } else {
    char log[1024] = {0};
    b->GetShaderInfoLog(shader, sizeof(log), NULL, log);
    fprintf(stderr, "Text shader compilation failed: %s\n", log);
  }
  b->DeleteShader(shader);
  return ok;
}

TextBuffer *text_buffer_create(void) {
  TextBuffer *b = calloc(1, sizeof(*b));
  if (!b)
    return NULL;
#define LOAD(name) if (!(b->name = SDL_GL_GetProcAddress("gl" #name))) goto fail
  LOAD(CreateShader);
  LOAD(ShaderSource);
  LOAD(CompileShader);
  LOAD(GetShaderiv);
  LOAD(GetShaderInfoLog);
  LOAD(DeleteShader);
  LOAD(CreateProgram);
  LOAD(AttachShader);
  LOAD(BindAttribLocation);
  LOAD(LinkProgram);
  LOAD(GetProgramiv);
  LOAD(GetProgramInfoLog);
  LOAD(UseProgram);
  LOAD(DeleteProgram);
  LOAD(GenBuffers);
  LOAD(BindBuffer);
  LOAD(BufferData);
  LOAD(GetBufferParameteriv);
  LOAD(BufferSubData);
  LOAD(DeleteBuffers);
  LOAD(EnableVertexAttribArray);
  LOAD(VertexAttribPointer);
#undef LOAD

  // Bridge the existing compatibility camera and draw_tint, including the
  // translated shipyard panel. The only array input is an explicit position.
  static const char vertex[] =
      "#version 120\n"
      "attribute vec2 position;\n"
      "varying vec4 tint;\n"
      "void main() {\n"
      "  gl_Position = gl_ModelViewProjectionMatrix * vec4(position, 0.0, 1.0);\n"
      "  tint = gl_Color;\n"
      "}\n";
  static const char fragment[] =
      "#version 120\n"
      "varying vec4 tint;\n"
      "void main() { gl_FragColor = tint; }\n";
  b->program = b->CreateProgram();
  if (!b->program || !attach(b, GL_VERTEX_SHADER, vertex) || !attach(b, GL_FRAGMENT_SHADER, fragment))
    goto fail;
  b->BindAttribLocation(b->program, 0, "position");
  b->LinkProgram(b->program);
  GLint linked = 0;
  b->GetProgramiv(b->program, GL_LINK_STATUS, &linked);
  if (!linked) {
    char log[1024] = {0};
    b->GetProgramInfoLog(b->program, sizeof(log), NULL, log);
    fprintf(stderr, "Text program link failed: %s\n", log);
    goto fail;
  }
  b->GenBuffers(1, &b->vbo);
  if (!b->vbo)
    goto fail;
  GLint previous, size = 0;
  glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &previous);
  b->BindBuffer(GL_ARRAY_BUFFER, b->vbo);
  b->BufferData(GL_ARRAY_BUFFER, sizeof(b->vertices), NULL, GL_STREAM_DRAW);
  b->GetBufferParameteriv(GL_ARRAY_BUFFER, GL_BUFFER_SIZE, &size);
  b->BindBuffer(GL_ARRAY_BUFFER, previous);
  if (size != sizeof(b->vertices))
    goto fail;
  return b;
fail:
  text_buffer_destroy(b);
  return NULL;
}

static void submit(void *context, int count) {
  TextBuffer *b = context;
  GLint program;
  glGetIntegerv(GL_CURRENT_PROGRAM, &program);
  glPushClientAttrib(GL_CLIENT_VERTEX_ARRAY_BIT);
  b->UseProgram(b->program);
  b->BindBuffer(GL_ARRAY_BUFFER, b->vbo);
  b->BufferSubData(GL_ARRAY_BUFFER, 0, count * sizeof(Vec2), b->vertices);
  b->EnableVertexAttribArray(0);
  b->VertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(Vec2), NULL);
  glDrawArrays(GL_TRIANGLES, 0, count);
  glPopClientAttrib();
  b->UseProgram(program);
}

TextBatch text_batch(TextBuffer *b) {
  return (TextBatch){b->vertices, VERTICES, b, submit};
}

void text_buffer_destroy(TextBuffer *b) {
  if (b->vbo)
    b->DeleteBuffers(1, &b->vbo);
  if (b->program)
    b->DeleteProgram(b->program);
  free(b);
}
