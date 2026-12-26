#include <fbxtool/fbx/BoneMap.h>

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <stdexcept>

using namespace FbxTool::Fbx;

namespace
{
BoneMap LoadText(const char *text)
{
	const auto path = std::filesystem::temp_directory_path() / "fbxtool-bone-map-test.yaml";
	std::ofstream{path} << text;
	return LoadBoneMap(path);
}
} // namespace

TEST_CASE("The bone maps kept with the tool load")
{
	const std::filesystem::path folder{FBXTOOL_BONE_MAP_DIR};
	CHECK(LoadBoneMap(folder / "mixamo-to-autodesk.yaml").at("mixamorig:Hips") == "Hips");
	CHECK(LoadBoneMap(folder / "mixamo-to-metahuman.yaml").at("mixamorig:Hips") == "pelvis");
	CHECK(LoadBoneMap(folder / "resonance-to-autodesk.yaml").at("pelvis01") == "Hips");
	CHECK(LoadBoneMap(folder / "motus-to-metahuman.yaml").at("Spine2") == "spine_05");
}

TEST_CASE("A bone map that cannot be used is refused")
{
	CHECK_THROWS_AS((void)LoadBoneMap("no-such-file.yaml"), std::runtime_error);
	CHECK_THROWS_AS((void)LoadText("bones: []"), std::runtime_error);
	CHECK_THROWS_AS((void)LoadText("joints: [{oldName: a}]"), std::runtime_error);
	CHECK_THROWS_AS(
	    (void)LoadText("joints: [{oldName: a, newName: b}, {oldName: a, newName: c}]"),
	    std::runtime_error);
}
