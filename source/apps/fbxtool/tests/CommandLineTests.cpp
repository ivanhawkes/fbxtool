#include <doctest/doctest.h>

#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <sys/wait.h>

namespace
{
const std::filesystem::path kSample =
    std::filesystem::path{FBXTOOL_SAMPLE_DIR} / "maya_character_7500_binary.fbx";

int Run(std::string_view arguments)
{
	const int status =
	    std::system(std::format("\"{}\" {} >/dev/null 2>&1", FBXTOOL_PATH, arguments).c_str());
	return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

std::string ReadFile(const std::filesystem::path &path)
{
	std::ifstream stream{path, std::ios::binary};
	return {std::istreambuf_iterator<char>{stream}, {}};
}

std::filesystem::path EmptyFolder(std::string_view name)
{
	const auto folder = std::filesystem::temp_directory_path() / name;
	std::filesystem::remove_all(folder);
	std::filesystem::create_directories(folder);
	return folder;
}
} // namespace

TEST_CASE("The exit code tells a misuse from a failure")
{
	CHECK(Run("--help") == 0);
	CHECK(Run("") == 2);
	CHECK(Run("--nonsense") == 2);
	CHECK(Run("-i") == 2);
	CHECK(Run("-b") == 2);
	CHECK(Run("-i no-such-file.fbx") == 1);
}

TEST_CASE("The scene is turned to Z up only when asked")
{
	const auto folder = EmptyFolder("fbxtool-cli-axes");
	const std::string input = kSample.string();
	const auto once = folder / "walk.fbx";
	const auto again = folder / "again.fbx";
	CHECK(Run(std::format("-i \"{}\" -o \"{}\"", input, once.string())) == 0);
	CHECK(Run(std::format("-i \"{}\" -o \"{}\"", input, again.string())) == 0);
	CHECK((ReadFile(once) == ReadFile(again)));
	CHECK(Run(std::format("-z -i \"{}\" -o \"{}\"", input, again.string())) == 0);
	CHECK((ReadFile(once) != ReadFile(again)));
}

TEST_CASE("A file's name may be in any script")
{
	const auto folder = EmptyFolder("fbxtool-cli-歩く");
	std::filesystem::copy_file(kSample, folder / "marché.fbx");
	CHECK(
	    Run(std::format(
	        "-i \"{}\" -o \"{}\"", (folder / "marché.fbx").string(), (folder / "走る.fbx").string())) ==
	    0);
	CHECK(std::filesystem::exists(folder / "走る.fbx"));
}

TEST_CASE("A failed conversion leaves the file it would replace")
{
	const auto folder = EmptyFolder("fbxtool-cli-failure");
	std::ofstream{folder / "broken.fbx"} << "not an FBX file";
	CHECK(Run(std::format("-i \"{}\"", (folder / "broken.fbx").string())) == 1);
	CHECK(std::filesystem::file_size(folder / "broken.fbx") == 15);
}

TEST_CASE("A bulk conversion takes every FBX file of a folder and reports a bad one")
{
	const auto folder = EmptyFolder("fbxtool-cli-bulk");
	std::filesystem::copy_file(kSample, folder / "walk.fbx");
	std::filesystem::copy_file(kSample, folder / "RUN.FBX");
	std::ofstream{folder / "notes.txt"} << "not converted";
	const std::string command =
	    std::format("-b -i \"{}\" -o \"{}\"", folder.string(), (folder / "out").string());
	CHECK(Run(command) == 0);
	CHECK(std::filesystem::exists(folder / "out/walk.fbx"));
	CHECK(std::filesystem::exists(folder / "out/RUN.FBX"));
	CHECK(!std::filesystem::exists(folder / "out/notes.txt"));

	std::ofstream{folder / "broken.fbx"} << "not an FBX file";
	CHECK(Run(command) == 1);
}
