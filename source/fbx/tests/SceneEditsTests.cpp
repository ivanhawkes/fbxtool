#include <fbxtool/fbx/SceneEdits.h>

#include "Fixture.h"

#include <doctest/doctest.h>
#include <ufbx.h>

#include <cmath>
#include <stdexcept>

using namespace FbxTool::Fbx;

namespace
{
constexpr double kTolerance = 1e-3;

void CheckNear(const ufbx_vec3 &actual, const ufbx_vec3 &expected)
{
	CHECK(std::abs(actual.x - expected.x) < kTolerance);
	CHECK(std::abs(actual.y - expected.y) < kTolerance);
	CHECK(std::abs(actual.z - expected.z) < kTolerance);
}

// Every node's place in the world, over the first animation, is the old one turned from Y up to Z up.
void CheckTurned(const std::string &before, const std::string &after)
{
	const ScenePointer old = LoadScene(before);
	const ScenePointer turned = LoadScene(after);
	REQUIRE(old->nodes.count == turned->nodes.count);
	CHECK(turned->settings.axes.up == UFBX_COORDINATE_AXIS_POSITIVE_Z);
	CHECK(turned->settings.axes.front == UFBX_COORDINATE_AXIS_NEGATIVE_Y);

	constexpr int kSamples = 5;
	for (int sample = 0; sample < kSamples; ++sample)
	{
		const double time =
		    old->anim->time_begin + (old->anim->time_end - old->anim->time_begin) * sample / kSamples;
		const ScenePointer oldPose{ufbx_evaluate_scene(old.get(), nullptr, time, nullptr, nullptr)};
		const ScenePointer newPose{ufbx_evaluate_scene(turned.get(), nullptr, time, nullptr, nullptr)};
		REQUIRE(oldPose);
		REQUIRE(newPose);
		for (std::size_t index = 1; index < old->nodes.count; ++index)
		{
			const ufbx_matrix &a = oldPose->nodes[index]->node_to_world;
			const ufbx_matrix &b = newPose->nodes[index]->node_to_world;
			CAPTURE(oldPose->nodes[index]->name.data);
			for (std::size_t column = 0; column < 4; ++column)
				CheckNear(b.cols[column], {{{a.cols[column].x, -a.cols[column].z, a.cols[column].y}}});
		}
	}

	for (std::size_t index = 0; index < old->skin_clusters.count; ++index)
	{
		const ufbx_vec3 a = old->skin_clusters[index]->bind_to_world.cols[3];
		CheckNear(turned->skin_clusters[index]->bind_to_world.cols[3], {{{a.x, -a.z, a.y}}});
	}
}
} // namespace

TEST_CASE("Bones are renamed and nothing else is")
{
	for (const std::string name : {"maya_character_7500_binary.fbx", "maya_character_7500_ascii.fbx"})
	{
		CAPTURE(name);
		const std::string bytes = ReadSample(name);
		const ScenePointer before = LoadScene(bytes);
		REQUIRE(before->bones.count > 1);
		const std::string bone = before->bones[1]->instances[0]->name.data;

		Document document = Document::Parse(bytes);
		CHECK(RenameBones(document, {{bone, "renamed"}, {"no such bone", "other"}}).size() == 1);
		const ScenePointer after = LoadScene(document.Serialise());
		CHECK(ufbx_find_node(after.get(), bone.c_str()) == nullptr);
		CHECK(ufbx_find_node(after.get(), "renamed") != nullptr);
		CHECK(after->nodes.count == before->nodes.count);
		CHECK(after->skin_clusters.count == before->skin_clusters.count);
	}
}

TEST_CASE("The first animation takes the new name")
{
	Document document = Document::Parse(ReadSample("maya_anim_layers_7500_binary.fbx"));
	CHECK(!RenameFirstAnimation(document, "walk").empty());
	CHECK(std::string_view{LoadScene(document.Serialise())->anim_stacks[0]->name.data} == "walk");
}

TEST_CASE("A Y-up scene is turned to Z up with its animation and its skin")
{
	for (const std::string name :
	     {"maya_character_7500_binary.fbx", "maya_character_7500_ascii.fbx",
	      "maya_transform_animation_7500_binary.fbx", "maya_transform_animation_7500_ascii.fbx",
	      "maya_anim_layers_7500_binary.fbx", "maya_advanced_skinned_pivot_7700_binary.fbx",
	      "maya_transformed_skin_7700_ascii.fbx", "motionbuilder_cube_7700_binary.fbx",
	      "casegen_rotation_order_7500_binary.fbx", "casegen_rotation_space_7500_ascii.fbx"})
	{
		CAPTURE(name);
		const std::string bytes = ReadSample(name);
		Document document = Document::Parse(bytes);
		REQUIRE(TurnScene(document, UpAxis::Z));
		CheckTurned(bytes, document.Serialise());
	}
}

TEST_CASE("A Z-up scene is turned back to Y up")
{
	const std::string bytes = ReadSample("maya_transform_animation_7500_binary.fbx");
	Document document = Document::Parse(bytes);
	REQUIRE(TurnScene(document, UpAxis::Z));
	REQUIRE(TurnScene(document, UpAxis::Y));
	const std::string yUp = document.Serialise();
	CHECK(LoadScene(yUp)->settings.axes.up == UFBX_COORDINATE_AXIS_POSITIVE_Y);
	CHECK(LoadScene(yUp)->settings.axes.front == UFBX_COORDINATE_AXIS_POSITIVE_Z);
	REQUIRE(TurnScene(document, UpAxis::Z));
	CheckTurned(yUp, document.Serialise());
	CheckTurned(bytes, document.Serialise());
}

TEST_CASE("A Y-up scene is left as it is by default")
{
	const std::string bytes = ReadSample("maya_character_7500_binary.fbx");
	Document document = Document::Parse(bytes);
	REQUIRE(TurnScene(document, UpAxis::Y));
	CHECK((document.Serialise() == bytes));
}

TEST_CASE("A scene that is Z up already is left alone")
{
	Document document = Document::Parse(ReadSample("maya_character_7500_binary.fbx"));
	REQUIRE(TurnScene(document, UpAxis::Z));
	const std::string once = document.Serialise();
	REQUIRE(TurnScene(document, UpAxis::Z));
	CHECK((document.Serialise() == once));
}

TEST_CASE("Mixamo fixes and IK joints build on the renamed skeleton")
{
	for (const std::string name : {"maya_dq_weights_7500_binary.fbx", "maya_dq_weights_7500_ascii.fbx"})
	{
		CAPTURE(name);
		const std::string bytes = ReadSample(name);
		const ScenePointer before = LoadScene(bytes);
		const ufbx_node *deepest = before->bones[0]->instances[0];
		for (const ufbx_bone *bone : before->bones)
		{
			if (bone->instances[0]->node_depth > deepest->node_depth)
				deepest = bone->instances[0];
		}
		REQUIRE(deepest->node_depth > 1);
		const ufbx_node *top = deepest;
		while (top->parent->bone)
			top = top->parent;

		Document document = Document::Parse(bytes);
		(void)RenameBones(document, {{top->name.data, "Hips"}, {deepest->name.data, "LeftFoot"}});
		ApplyMixamoFixes(document);
		AddIkJoints(document);
		const ScenePointer after = LoadScene(document.Serialise());

		const ufbx_node *hips = ufbx_find_node(after.get(), "Hips");
		REQUIRE(hips);
		CHECK(std::string_view{hips->parent->name.data} == "Root");
		CHECK(hips->parent->bone != nullptr);
		CHECK(std::string_view{hips->parent->parent->name.data} == "RootProxy");

		const ufbx_node *foot = ufbx_find_node(after.get(), "LeftFoot");
		const ufbx_node *target = ufbx_find_node(after.get(), "LeftFootIKTarget");
		const ufbx_node *weight = ufbx_find_node(after.get(), "LeftFootIKWeight");
		REQUIRE(foot);
		REQUIRE(target);
		REQUIRE(weight);
		CHECK(target->parent == foot);
		const ufbx_vec3 at = foot->node_to_world.cols[3];
		CheckNear(target->node_to_world.cols[3], {{{at.x, 0.0, at.z}}});
		CheckNear(weight->node_to_world.cols[3], {{{at.x, at.y + 100.0, at.z}}});
		CHECK(ufbx_find_node(after.get(), "RightHandIK") == nullptr);
	}
}

TEST_CASE("A MetaHuman's pelvis gets a root without rotation, and stays where it was")
{
	const std::string bytes = ReadSample("maya_dq_weights_7500_binary.fbx");
	const ScenePointer before = LoadScene(bytes);
	const ufbx_node *top = before->bones[0]->instances[0];
	while (top->parent->bone)
		top = top->parent;

	Document document = Document::Parse(bytes);
	(void)RenameBones(document, {{top->name.data, "pelvis"}});
	REQUIRE(TurnScene(document, UpAxis::Z));
	ApplyMixamoFixes(document);
	const ScenePointer after = LoadScene(document.Serialise());

	const ufbx_node *root = ufbx_find_node(after.get(), "root");
	const ufbx_node *pelvis = ufbx_find_node(after.get(), "pelvis");
	REQUIRE(root);
	REQUIRE(pelvis);
	CHECK(root->parent->is_root);
	CHECK(root->bone != nullptr);
	CHECK(pelvis->parent == root);
	CHECK(ufbx_find_node(after.get(), "RootProxy") == nullptr);
	CHECK(root->local_transform.rotation.w == 1.0);
	const ufbx_vec3 at = top->node_to_world.cols[3];
	CheckNear(pelvis->node_to_world.cols[3], {{{at.x, -at.z, at.y}}});
}

TEST_CASE("Hips under another object are refused, since moving them would shift the skeleton")
{
	const std::string bytes = ReadSample("maya_character_7500_binary.fbx");
	const ScenePointer scene = LoadScene(bytes);
	const ufbx_node *top = scene->bones[0]->instances[0];
	while (top->parent->bone)
		top = top->parent;
	REQUIRE(!top->parent->is_root);
	Document document = Document::Parse(bytes);
	(void)RenameBones(document, {{top->name.data, "Hips"}});
	CHECK_THROWS_AS(ApplyMixamoFixes(document), std::runtime_error);
}

TEST_CASE("A file from before FBX 7 is refused")
{
	const Document document = Document::Parse(ReadSample("maya_character_6100_binary.fbx"));
	CHECK_THROWS_AS(RequireEditable(document), std::runtime_error);
}
