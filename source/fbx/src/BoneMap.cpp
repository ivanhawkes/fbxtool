#include <fbxtool/fbx/BoneMap.h>

#include <yaml-cpp/yaml.h>

#include <format>
#include <stdexcept>

namespace FbxTool::Fbx
{
BoneMap LoadBoneMap(const std::filesystem::path &path)
{
	try
	{
		const YAML::Node joints = YAML::LoadFile(path.string())["joints"];
		if (!joints.IsSequence())
			throw std::runtime_error{"it has no 'joints' list"};

		BoneMap boneMap;
		for (const YAML::Node &joint : joints)
		{
			const auto oldName = joint["oldName"].as<std::string>();
			if (!boneMap.emplace(oldName, joint["newName"].as<std::string>()).second)
				throw std::runtime_error{std::format("it maps '{}' twice", oldName)};
		}
		return boneMap;
	}
	catch (const std::exception &error)
	{
		throw std::runtime_error{std::format("bone map {}: {}", path.string(), error.what())};
	}
}
} // namespace FbxTool::Fbx
