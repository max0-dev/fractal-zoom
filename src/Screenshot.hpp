#pragma once
#include <string>

// Reads the current default-framebuffer contents (width x height) and writes them as a PNG.
bool saveScreenshot(const std::string& path, int width, int height);
