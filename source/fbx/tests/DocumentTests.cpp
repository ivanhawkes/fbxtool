#include <fbxtool/fbx/Document.h>

#include "Fixture.h"

#include <doctest/doctest.h>

#include <stdexcept>

using namespace FbxTool::Fbx;

TEST_CASE("A binary file is written back to the byte")
{
	for (const std::string name :
	     {"maya_character_7500_binary.fbx", "maya_anim_layers_7500_binary.fbx",
	      "max_transformed_skin_7500_binary.fbx", "motionbuilder_cube_7700_binary.fbx"})
	{
		CAPTURE(name);
		const std::string bytes = ReadSample(name);
		CHECK((Document::Parse(bytes).Serialise() == bytes));
	}
}

TEST_CASE("An ASCII file is the same document after a round trip")
{
	const std::string once = Document::Parse(ReadSample("maya_character_7500_ascii.fbx")).Serialise();
	CHECK((Document::Parse(once).Serialise() == once));
}

TEST_CASE("A damaged file is refused")
{
	const std::string bytes = ReadSample("maya_character_7500_binary.fbx");
	CHECK_THROWS_AS((void)Document::Parse(bytes.substr(0, bytes.size() / 2)), std::runtime_error);
	CHECK_THROWS_AS((void)Document::Parse("not an FBX file"), std::runtime_error);
	CHECK_THROWS_AS((void)Document::Parse("Objects: {"), std::runtime_error);
	CHECK_THROWS_AS((void)Document::Parse(""), std::runtime_error);
}

TEST_CASE("An array keeps its numbers through an edit")
{
	for (const std::string name : {"maya_character_7500_binary.fbx", "maya_character_7500_ascii.fbx"})
	{
		CAPTURE(name);
		Document document = Document::Parse(ReadSample(name));
		for (Record &object : document.Find("Objects")->children)
		{
			Record *keys = object.Find("KeyValueFloat");
			if (!keys)
				continue;
			const std::vector<double> numbers = ReadArray(*keys);
			REQUIRE(!numbers.empty());
			WriteArray(*keys, numbers);
			CHECK(ReadArray(*keys) == numbers);
		}
	}
}
