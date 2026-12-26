# FbxTool

A C++20 command-line tool that renames the bones and animations in FBX files, so they can move from
one source or engine to another. Developed with Clang 21 on NixOS, and built on Windows too.
[README](README.md) says how to use it.

## Rules

- **Read [coding standards](docs/coding-standards.md) before any change** to code, scripts, build
  files or data files, and review against it. It is the single source of truth for naming, layout,
  comments, errors, dependencies, tests and commits; this file does not restate it.
- **Run `scripts/check.sh` before every commit.** Work is not done until it passes. A finding is
  fixed, not suppressed.
- Tools come from `devenv.nix`. Install nothing globally, and hardcode no `/usr/bin` path. If a tool
  is missing, stop and name the package to add.
- Never write to the folder an animation came from while testing: give `-o` a scratch folder.

## Layout

- `source/fbx`: the library. `Document` reads and writes the file's records without interpreting
  them, `SceneEdits` changes them, and `BoneMap` reads the YAML maps.
- `source/apps/fbxtool`: the command line, and the only code that prints.
- `source/external`: every third-party dependency, pinned.
- `*-to-*.yaml`: the bone maps.

ufbx reads a file to check it and to evaluate transforms. It cannot write one, and its own document
tree drops value types, which is why `Document` exists.
