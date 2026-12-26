#pragma once

#include <fbxtool/fbx/BoneMap.h>
#include <fbxtool/fbx/Document.h>

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

struct ufbx_scene;

namespace FbxTool::Fbx
{
struct SceneDeleter
{
	void operator()(ufbx_scene *scene) const;
};
using ScenePointer = std::unique_ptr<ufbx_scene, SceneDeleter>;

// The scene the bytes of a file describe, with its transforms evaluated. Throws std::runtime_error
// when ufbx refuses them.
[[nodiscard]] ScenePointer LoadScene(std::string_view bytes);

struct RenamedBone
{
	std::string oldName;
	std::string newName;
};

// The edits below need the object identifiers and connections of FBX 7. RequireEditable throws
// std::runtime_error for a document without them.
void RequireEditable(const Document &document);

// Renames every bone the map names, and returns them in the file's order. A bone that becomes "Hips"
// is also centred over the origin, since Mixamo leaves it slightly off.
std::vector<RenamedBone> RenameBones(Document &document, const BoneMap &boneMap);

// Gives a Mixamo character's meshes their proper names and a parent, and its skeleton a root bone,
// above "pelvis" for a MetaHuman or "Hips" for any other. Turn the scene first: the root is then
// without rotation, whichever way is up. Throws std::runtime_error when one of them is not at the top
// of the scene, as Mixamo has them.
void ApplyMixamoFixes(Document &document);

// Adds the joints a CRYENGINE skeleton is posed by. A joint whose parent bone is missing is left out.
void AddIkJoints(Document &document);

// Renames the first animation, and returns its old name, empty when the file has no animation.
std::string RenameFirstAnimation(Document &document, std::string_view name);

// The frames a scene can be turned to, both right-handed with +X to the right.
enum class UpAxis : std::uint8_t
{
	// Front +Z: Jettison's, glTF's and Maya's.
	Y,

	// Front -Y: Unreal Engine's importer's, CRYENGINE's and 3ds Max's.
	Z,
};

// Turns the scene to the frame. Returns false, changing nothing, for a left-handed scene, which no
// rotation can turn into one.
bool TurnScene(Document &document, UpAxis upAxis);
} // namespace FbxTool::Fbx
