#pragma once

#include <filesystem>
#include <functional>
#include <map>
#include <string>

namespace FbxTool::Fbx
{
// New bone names by the names they replace.
using BoneMap = std::map<std::string, std::string, std::less<>>;

// Throws std::runtime_error, naming the file, when it cannot be read or is not a bone map.
[[nodiscard]] BoneMap LoadBoneMap(const std::filesystem::path &path);
} // namespace FbxTool::Fbx
