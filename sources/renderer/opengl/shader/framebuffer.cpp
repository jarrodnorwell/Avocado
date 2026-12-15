#if __APPLE__
#include <TargetConditionals.h>
#endif

#if TARGET_OS_IPHONE

#include "avocado/renderer/opengl/shader/framebuffer.h"

#else

#include "renderer/opengl/shader/framebuffer.h"

#endif // TARGET_OS_IPHONE

#include <fmt/core.h>

GLuint Framebuffer::currentId = 0;

Framebuffer::Framebuffer(GLuint colorTexture)
{
    GLint currentFramebuffer;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &currentFramebuffer);

    glGenFramebuffers(1, &id);
    glBindFramebuffer(GL_FRAMEBUFFER, id);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, colorTexture, 0);

    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
    {
        fmt::print("[GL] Framebuffer is not complete!\n");
    }

    glBindFramebuffer(GL_FRAMEBUFFER, currentFramebuffer);
}

Framebuffer::~Framebuffer()
{
    if (currentId == id)
        currentId = 0;

    glDeleteFramebuffers(1, &id);
}

void Framebuffer::bind()
{
    if (currentId != id)
    {
        currentId = id;
        glBindFramebuffer(GL_FRAMEBUFFER, id);
    }
}

GLuint Framebuffer::get() { return id; }