#pragma once

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>

inline std::string ReadSample(std::string_view name)
{
	std::ifstream stream{std::filesystem::path{FBXTOOL_SAMPLE_DIR} / name, std::ios::binary};
	REQUIRE(stream);
	return {std::istreambuf_iterator<char>{stream}, {}};
}
