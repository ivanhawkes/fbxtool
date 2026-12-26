# FBXTool

This is a tool I have adapted from [another project](https://github.com/L0rdCha0s/FBXJointRenamer) to help me process animated characters and animations into a format that is friendlier for the engine they are going to, such as Unreal Engine or CRYENGINE.

A lot of sources for animations have unique names for the same basic set of bones, and this can add a lot of time to an otherwise automatic task.

It can:

* bulk rename bones, using a YAML configuration file
* rename the first animation in an FBX file so it matches the actual file name. It always does this, so I can bulk rename animations with a command line or regex based renaming utility
* turn a scene to Y up, or to Z up for Unreal Engine and CRYENGINE
* apply a few fixes specific to Mixamo characters
* add IK bones to the skeleton (CRYENGINE SPECIFIC)

Everything else in the file is written back as it was read, in the format it came in, binary or ASCII. Only the comments in an ASCII file are lost. It needs FBX 7 (2011) or later; most exporters have written that for years.

## AI disclosure

This project uses AI. For version 2.0.0, Claude, Anthropic's AI model, wrote most of the code, tests, build files and documentation through Claude Code, directed by Ivan Hawkes. That covers the move from the Autodesk FBX SDK to CMake and Clang, and both MetaHuman bone maps. Release 0.1 is the version from before this.

# Example Use

One file, with the Mixamo names and fixes:

```
fbxtool -i human_female.fbx -o renamed/human_female.fbx -v -j mixamo-to-autodesk.yaml -f
```

A whole folder of Motus animations, for a MetaHuman in Unreal Engine:

```
fbxtool -b -i ../motus/locomotion -o renamed -j motus-to-metahuman.yaml -z
```

The same for Mixamo, where `-f` also adds the root bone a MetaHuman needs:

```
fbxtool -b -i mixamo -o renamed -j mixamo-to-metahuman.yaml -f -z
```

Without `-o`, a single file is replaced. Run the program with `-h` to see all the options.

## Which way is up

The tool writes a right-handed scene with Y up and +Z to the front, as Jettison, glTF and Maya have it. A file that is already like that keeps its transforms untouched. `-z` writes Z up and -Y to the front instead: use it for Unreal Engine and CRYENGINE, where a root bone then comes out with no rotation. Only the objects at the top of the scene are turned, with the bind poses to match; every bone below them keeps its keys.

# Bone Maps

| File | From | To |
| --- | --- | --- |
| `mixamo-to-autodesk.yaml` | Mixamo | Autodesk (HumanIK) names |
| `mixamo-to-metahuman.yaml` | Mixamo | Unreal Engine 5.8 MetaHuman body |
| `resonance-to-autodesk.yaml` | Resonance | Autodesk names |
| `motus-to-metahuman.yaml` | Motus, with Autodesk names | Unreal Engine 5.8 MetaHuman body |

It's quite easy to make your own. Only `oldName` and `newName` are read; bones that aren't listed keep their names:

```yaml
joints:
  - oldName: mixamorig:Hips
    newName: Hips
```

A map changes names, not proportions, the number of bones or the way each bone points. MetaHuman has more spine, neck and hand bones than Motus or Mixamo, and Mixamo's bones point along Y where MetaHuman's point along X. Use Unreal's IK Retargeter to fit the animations to a MetaHuman's body.

# Building the Code

It builds with CMake, Ninja and Clang 21 as C++20, and is developed on NixOS. `devenv shell` provides the tools:

```
devenv shell
cmake --preset clang-release
cmake --build --preset clang-release
./build/clang-release/source/apps/fbxtool/fbxtool -h
```

The first configure downloads the libraries, at pinned versions: [ufbx](https://github.com/ufbx/ufbx) to read FBX, [yaml-cpp](https://github.com/jbeder/yaml-cpp) and, for the tests, [doctest](https://github.com/doctest/doctest). The Autodesk FBX SDK is no longer needed.

## On Windows

You need [Visual Studio's Build Tools](https://visualstudio.microsoft.com/downloads/) with "Desktop development with C++", for its libraries, and [LLVM](https://github.com/llvm/llvm-project/releases), CMake and Ninja on the `PATH`. The commands are the same, without `devenv`:

```
cmake --preset clang-release
cmake --build --preset clang-release
.\build\clang-release\source\apps\fbxtool\fbxtool.exe -h
```

Visual Studio's library refuses a Clang older than it knows: Visual Studio 2022 takes Clang 20, and Visual Studio 2026 needs Clang 22 or newer. The tool needs Windows 10 version 1903 or later.

## Releases

```
cmake --workflow --preset release
```

builds, tests and packages the tool for the system it runs on, as `build/release/fbxtool-<version>-<system>`, a `.tar.gz` on Linux and a `.zip` on Windows. The archive holds the executable and the bone maps. The executable is static, so nothing else has to be installed.

GitHub Actions does this for both systems on every push. To publish the archives on the [releases page](https://github.com/ivanhawkes/fbxtool/releases), set the version in `CMakeLists.txt`, then push a tag of the same number:

```
git tag v2.0.0
git push origin v2.0.0
```

## Checks

`scripts/check.sh` runs the tests and checks the code against the [coding standards](docs/coding-standards.md).
