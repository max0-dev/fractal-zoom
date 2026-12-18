#include "Screenshot.hpp"

#include <glad/glad.h>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

#include <cstdio>
#include <vector>

bool saveScreenshot(const std::string& path, int w, int h)
{
    std::vector<unsigned char> px(size_t(w) * h * 3);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadBuffer(GL_BACK);
    glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, px.data());
    stbi_flip_vertically_on_write(1); // OpenGL's origin is bottom-left, PNG's is top-left
    bool ok = stbi_write_png(path.c_str(), w, h, 3, px.data(), w * 3) != 0;
    std::printf(ok ? "saved %s\n" : "failed to save %s\n", path.c_str());
    return ok;
}
