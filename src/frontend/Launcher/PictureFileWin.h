// PictureFileWin: choosing and reading a picture file (M7b). Windows only.
#pragma once

#include "OutlineFinder.h"  // ColourPicture

#include <filesystem>
#include <optional>
#include <string>

namespace srxr::frontend::picture {

// Windows' own "open file" window. nullopt: cancelled, or error says why.
std::optional<std::filesystem::path> choosePicture(void* hwnd, std::string& error);

// Any picture Windows can read (JPEG, PNG, and HEIC where its extension is installed), turned
// the way the camera was held, at most maxPixels long on its longer side. nullopt with the
// cause. Works on any thread.
std::optional<detection::ColourPicture> readPicture(const std::filesystem::path& file, int maxPixels, std::string& error);

}  // namespace srxr::frontend::picture
