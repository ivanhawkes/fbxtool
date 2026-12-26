#include <ufbx.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include <fbxtool/fbx/BoneMap.h>
#include <fbxtool/fbx/Document.h>
#include <fbxtool/fbx/SceneEdits.h>

namespace
{
using namespace FbxTool;

constexpr int kUsageExitCode = 2;

constexpr std::string_view kUsage =
    "Usage: fbxtool -i <file> [-o <file>] [options]\n"
    "       fbxtool -b [-i <folder>] -o <folder> [options]\n"
    "\n"
    "  -i, --input-files <path>   the FBX file, or with -b the folder of them (default: this one)\n"
    "  -o, --output-files <path>  where to write it (default: over the input), or with -b the folder\n"
    "  -b, --bulk                 process every FBX file in the input folder\n"
    "  -j, --joints <file>        rename the bones by this YAML bone map\n"
    "  -f, --fixamo               apply fixes to a Mixamo model\n"
    "  -k, --add-ik               add standard IK bones to the model\n"
    "  -z, --z-up                 turn the scene to Z up, for Unreal Engine and CRYENGINE (default: Y "
    "up)\n"
    "  -v, --verbose              print each bone as it is renamed\n"
    "  -h, --help                 print this help\n";

struct Options
{
	std::filesystem::path input;
	std::filesystem::path output;
	std::filesystem::path joints;
	bool isBulk{false};
	bool isVerbose{false};
	bool addsIk{false};
	bool fixesMixamo{false};
	bool turnsToZUp{false};
	bool showsHelp{false};
};

class UsageError : public std::runtime_error
{
  public:
	using std::runtime_error::runtime_error;
};

Options ParseOptions(int argc, char **argv)
{
	Options options;
	for (int index = 1; index < argc; ++index)
	{
		const std::string_view flag{argv[index]};
		const auto value = [&]() -> std::string_view
		{
			if (index + 1 == argc)
				throw UsageError{std::format("{} needs a value", flag)};
			return argv[++index];
		};
		if (flag == "-i" || flag == "--input-files")
			options.input = value();
		else if (flag == "-o" || flag == "--output-files")
			options.output = value();
		else if (flag == "-j" || flag == "--joints")
			options.joints = value();
		else if (flag == "-b" || flag == "--bulk")
			options.isBulk = true;
		else if (flag == "-v" || flag == "--verbose")
			options.isVerbose = true;
		else if (flag == "-k" || flag == "--add-ik")
			options.addsIk = true;
		else if (flag == "-f" || flag == "--fixamo")
			options.fixesMixamo = true;
		else if (flag == "-z" || flag == "--z-up")
			options.turnsToZUp = true;
		else if (flag == "-h" || flag == "--help")
			options.showsHelp = true;
		else
			throw UsageError{std::format("unknown argument '{}'", flag)};
	}
	if (options.showsHelp)
		return options;
	if (options.isBulk && options.output.empty())
		throw UsageError{"a bulk conversion needs an output folder"};
	if (!options.isBulk && options.input.empty())
		throw UsageError{"there is no input file"};
	return options;
}

std::string ReadFile(const std::filesystem::path &path)
{
	std::ifstream stream{path, std::ios::binary};
	if (!stream || std::filesystem::is_directory(path))
		throw std::runtime_error{"cannot open the file"};
	std::string bytes{std::istreambuf_iterator<char>{stream}, {}};
	if (stream.bad())
		throw std::runtime_error{"cannot read the file"};
	return bytes;
}

// Through a file beside it, so a failed write leaves the old one whole: the output may be the input.
void WriteFile(const std::filesystem::path &path, const std::string &bytes)
{
	std::filesystem::path partial = path;
	partial += ".partial";
	try
	{
		std::ofstream stream{partial, std::ios::binary | std::ios::trunc};
		stream.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
		stream.close();
		if (!stream)
			throw std::runtime_error{std::format("cannot write {}", partial.string())};
		std::filesystem::rename(partial, path);
	}
	catch (...)
	{
		// The first failure is the one to report.
		std::error_code ignored;
		std::filesystem::remove(partial, ignored);
		throw;
	}
}

void PrintScene(const ufbx_scene &scene)
{
	const ufbx_metadata &metadata = scene.metadata;
	std::cout << std::format(
	    "  FBX {} {}, by {}\n  {} bones, {} meshes\n", metadata.version,
	    metadata.ascii ? "ASCII" : "binary",
	    std::string_view{metadata.creator.data, metadata.creator.length}, scene.bones.count,
	    scene.meshes.count);
	for (const ufbx_anim_stack *stack : scene.anim_stacks)
		std::cout << std::format(
		    "  animation '{}'\n", std::string_view{stack->name.data, stack->name.length});
}

void PrintBones(const ufbx_scene &scene, const std::vector<Fbx::RenamedBone> &renamed)
{
	const auto print = [](std::string_view title, const ufbx_vec3 &vector)
	{
		std::cout << std::format(
		    "    {}: {:.6g}, {:.6g}, {:.6g}\n", title, vector.x, vector.y, vector.z);
	};
	for (const Fbx::RenamedBone &bone : renamed)
	{
		std::cout << std::format("  {} -> {}\n", bone.oldName, bone.newName);
		const ufbx_node *node = ufbx_find_node(&scene, bone.oldName.c_str());
		if (!node)
			continue;
		print("translation", ufbx_find_vec3(&node->props, "Lcl Translation", ufbx_zero_vec3));
		print("rotation", ufbx_find_vec3(&node->props, "Lcl Rotation", ufbx_zero_vec3));
		print("pre-rotation", ufbx_find_vec3(&node->props, "PreRotation", ufbx_zero_vec3));
		print("post-rotation", ufbx_find_vec3(&node->props, "PostRotation", ufbx_zero_vec3));
	}
}

void ProcessFile(
    const std::filesystem::path &input, const std::filesystem::path &output, const Options &options,
    const Fbx::BoneMap &boneMap)
{
	std::cout << std::format("{}\n", input.string());
	const std::string bytes = ReadFile(input);
	const Fbx::ScenePointer scene = Fbx::LoadScene(bytes);
	PrintScene(*scene);

	Fbx::Document document = Fbx::Document::Parse(bytes);
	Fbx::RequireEditable(document);
	const std::vector<Fbx::RenamedBone> renamed = Fbx::RenameBones(document, boneMap);
	if (options.isVerbose)
		PrintBones(*scene, renamed);
	if (!boneMap.empty())
		std::cout << std::format("  renamed {} bones\n", renamed.size());
	if (!Fbx::TurnScene(document, options.turnsToZUp ? Fbx::UpAxis::Z : Fbx::UpAxis::Y))
		std::cout << "  left-handed, so its axes are left as they are\n";
	if (options.fixesMixamo)
		Fbx::ApplyMixamoFixes(document);
	if (options.addsIk)
		Fbx::AddIkJoints(document);

	const std::string animation = input.stem().string();
	if (const std::string old = Fbx::RenameFirstAnimation(document, animation);
	    !old.empty() && old != animation)
		std::cout << std::format("  animation '{}' renamed '{}'\n", old, animation);

	const std::string result = document.Serialise();
	(void)Fbx::LoadScene(result);
	WriteFile(output, result);
	std::cout << std::format("  wrote {}\n", output.string());
}

bool IsFbxFile(const std::filesystem::path &path)
{
	std::string extension = path.extension().string();
	std::ranges::transform(
	    extension, extension.begin(),
	    [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
	return extension == ".fbx";
}

std::vector<std::filesystem::path> ListFbxFiles(const std::filesystem::path &folder)
{
	std::vector<std::filesystem::path> files;
	for (const auto &entry : std::filesystem::directory_iterator{folder})
	{
		if (entry.is_regular_file() && IsFbxFile(entry.path()))
			files.push_back(entry.path());
	}
	std::ranges::sort(files);
	return files;
}

int Run(const Options &options)
{
	const Fbx::BoneMap boneMap =
	    options.joints.empty() ? Fbx::BoneMap{} : Fbx::LoadBoneMap(options.joints);
	if (!options.isBulk)
	{
		ProcessFile(
		    options.input, options.output.empty() ? options.input : options.output, options, boneMap);
		return EXIT_SUCCESS;
	}

	std::filesystem::create_directories(options.output);
	const std::vector<std::filesystem::path> files =
	    ListFbxFiles(options.input.empty() ? "." : options.input);
	std::size_t failures = 0;
	for (const std::filesystem::path &file : files)
	{
		try
		{
			ProcessFile(file, options.output / file.filename(), options, boneMap);
		}
		catch (const std::exception &error)
		{
			++failures;
			std::cerr << std::format("fbxtool: {}: {}\n", file.string(), error.what());
		}
	}
	std::cout << std::format("{} files converted, {} failed\n", files.size() - failures, failures);
	return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
} // namespace

int main(int argc, char **argv)
{
	try
	{
		const Options options = ParseOptions(argc, argv);
		if (options.showsHelp)
		{
			std::cout << kUsage;
			return EXIT_SUCCESS;
		}
		return Run(options);
	}
	catch (const UsageError &error)
	{
		std::cerr << std::format("fbxtool: {}\n\n{}", error.what(), kUsage);
		return kUsageExitCode;
	}
	catch (const std::exception &error)
	{
		std::cerr << std::format("fbxtool: {}\n", error.what());
		return EXIT_FAILURE;
	}
}
