#if __APPLE__
#include <TargetConditionals.h>
#endif

#if TARGET_OS_IPHONE

#include "avocado/renderer/opengl/shader/texture.h"

#else

#include "renderer/opengl/shader/texture.h"

#endif // TARGET_OS_IPHONE

#include <fmt/core.h>

Texture::Texture(
    int width,
    int height,
    GLint internalFormat,
    GLint dataFormat,
    GLenum type,
    bool filter)
    : width(width),
      height(height),
      dataFormat(dataFormat),
      type(type),
      success(false)
{
    GLint lastTexture = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &lastTexture);
    
    while (glGetError() != GL_NO_ERROR)
    {
    }

    glGenTextures(1, &id);
    glBindTexture(GL_TEXTURE_2D, id);

    glTexImage2D(
        GL_TEXTURE_2D,
        0,
        internalFormat,
        width,
        height,
        0,
        dataFormat,
        type,
        nullptr);

    const GLenum error = glGetError();

    if (error != GL_NO_ERROR)
    {
        fmt::print(
            "[GL] Texture allocation failed: {}x{}, error=0x{:04X}\n",
            width, height, error);

        glBindTexture(GL_TEXTURE_2D, lastTexture);
        return;
    }

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER,
                    filter ? GL_LINEAR : GL_NEAREST);

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER,
                    filter ? GL_LINEAR : GL_NEAREST);

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);

    glBindTexture(GL_TEXTURE_2D, lastTexture);

    success = true;
}

Texture::~Texture() { glDeleteTextures(1, &id); }

void Texture::update(const void *data)
{
    glBindTexture(GL_TEXTURE_2D, id);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width, height, dataFormat, type, data);
}

void Texture::bind(int sampler)
{
    glActiveTexture(GL_TEXTURE0 + sampler);
    glBindTexture(GL_TEXTURE_2D, id);
}

GLuint Texture::get() { return id; }

int Texture::getWidth() { return width; }

int Texture::getHeight() { return height; }

bool Texture::isCreated() { return success; }