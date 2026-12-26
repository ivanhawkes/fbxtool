# Coding standards

These are Jettison's coding standards, applied to this tool. Its rules
for GPU code, simulation determinism, entity components and engine boundaries are left out, since
there is none of that here. Where the two disagree on anything else, Jettison's
`docs/coding-standards.md` is right and this file is corrected.

`scripts/check.sh` enforces what a script can: file names, formatting, warnings, tests and
clang-tidy. It passes before every commit. The rest is for the author and the reviewer.

## Language and toolchain

- C++20, Clang, CMake presets and Ninja. Developed with Clang 21 on Linux on x86-64, and built on
  Windows with Clang and Visual Studio's libraries by `.github/workflows/release.yml`.
- The tool and its library use standard C++, not a platform's own calls, so that both platforms build
  them. The scripts and the command-line tests are for Linux alone.
- Text is UTF-8 in `std::string`, with no wide-string types. On Windows `fbxtool.manifest` makes that
  true of arguments and file names. Formatting is `std::format`.
- Warnings are errors in `scripts/check.sh`. A new warning is fixed, not suppressed.
- `.clang-format` and `.clang-tidy` are Jettison's: Allman braces, tabs of 4 columns, 104 columns a
  line. A clang-tidy exclusion says why.
- No formatting change reaches inside a string literal.

## Layout

As in Jettison and Manifest:

| Path | Holds |
| --- | --- |
| `source/<module>/include/fbxtool/<module>/` | a module's public headers |
| `source/<module>/src/` | its sources and private headers |
| `source/<module>/tests/` | its suite, `<Subject>Tests.cpp`, and what the suite shares, `Fixture.h` |
| `source/apps/<name>/` | an executable: `main.cpp` and `tests/` |
| `source/external/` | third-party dependencies |

Each has its own `CMakeLists.txt`. A module is the library `fbxtool_<module>`, with the alias
`FbxTool::<Module>`.

## Naming

| Thing | Style | Example |
| --- | --- | --- |
| Types, enums, enum values | PascalCase | `Document`, `Placement::OnGround` |
| Functions and methods | PascalCase | `RenameBones` |
| Locals, parameters and struct fields | camelCase | `boneMap`, `oldName` |
| Class members | `m_` + camelCase | `m_version` |
| Pointer members | `m_p` + PascalCase | `m_pScene` |
| Constants | `k` + PascalCase | `kMaxDepth` |
| Macros and CMake options | `FBXTOOL_` + upper snake case | `FBXTOOL_WERROR` |
| Namespaces | `FbxTool::<Module>` | `FbxTool::Fbx` |
| C++ files | PascalCase, one main type a file; an executable's is `main.cpp` | `SceneEdits.cpp` |
| Content, script and document files | kebab-case | `mixamo-to-autodesk.yaml` |
| YAML keys | camelCase | `oldName` |
| CMake targets | snake_case | `fbxtool_fbx_tests` |

A bone map is named `<source>-to-<target>.yaml`.

## Constants

**Every magic number in production code is a named constant, even when it is used once.** Its name
says what it is, and its comment says why it is that value, when that is not plain. Not magic: the
arithmetic identities of a formula, such as 0, 1 and the 2 of a midpoint. Tests are exempt.

## Headers and includes

- `#pragma once`.
- Public headers: `#include <fbxtool/<module>/Name.h>`. Private headers in the same module use quotes.
- Order: the file's own header, third-party, standard library, then the project's, as separate blocks.
- Forward-declare in headers where a pointer or reference is enough.
- Configure a library on its CMake target, never with a macro in a header.

## Comments

**The test: a comment stays only if deleting it would lose something a competent reader cannot get
back from the code, its names and its types.** Before writing one, try to say it in the code.

What a comment is for:

- why the code has this shape, when the obvious alternative was rejected;
- the evidence, with the number, when a decision rests on a measurement;
- the hazard: what breaks if someone tidies it;
- the contract a public header promises that the signature cannot: preconditions, failures, units;
- in data and build files: a pinned version or a magic value, and why.

Deleted on sight: restating a name or type, narrating steps, explaining standard C++, copying the
header's comment onto the definition, section banners, and commented-out code. When code changes, a
comment whose reason changed is updated in the same edit.

## Ownership and lifetime

- `std::unique_ptr` by default, `std::shared_ptr` only when ownership is shared, and raw pointers and
  references for access without ownership. A C library's object gets a deleter (`ScenePointer`).
- Delete copy operations on a type that owns a resource.

## Errors

- Exceptions for failures at boundaries, such as a file or its format, with enough to act on. The
  message that reaches the user names the file.
- **Loading bytes.** A file the tool did not write is checked before anything follows it: every
  offset, length and count it declares lies within what it holds, in arithmetic that cannot overflow.
  Nothing is allocated for what the bytes merely claim. The checks live in one function per format.
- **Writing files.** A failed write leaves the old file whole, and a result is read back before it
  replaces anything.
- No returned error is dropped, unless a comment beside the call says why its failure cannot matter.
- An expected outcome, such as a lookup that can miss, returns `std::optional` or a null pointer.
- The library prints nothing. The command line reports results on standard output and failures on
  standard error, and exits with 0 for success, 1 for a failure and 2 for a misuse.

## Dependencies

Every third-party library goes through `source/external/CMakeLists.txt`: pinned by the hash of its
release's archive, fetched with `FetchContent`, included as a system library so that its warnings are
not ours, and given a comment with its licence and why it was chosen. Nothing is copied into the tree.
A library is used through its own interface, not a wrapper.

Its licence lets the tool be distributed as open source: MIT, BSD, zlib, Apache-2.0 and the like. It is
read in the library's own file. A fact about a library is checked against its source before code relies
on it. Where Jettison uses the same library, the version is Jettison's.

## Testing

- Every module has a doctest suite. Work is not done until its suite covers what it promised.
- Each format has a round-trip test.
- A change to transforms is tested by comparing every node's place in the world before and after, over
  the animation, in both binary and ASCII files.
- The sample files are ufbx's own, from its pinned archive. No FBX file is committed.

## Commits

The subject is `Area: what changed, and what it was for`. The body records what was measured and why the
change takes the shape it does, in plain prose. Each commit passes `scripts/check.sh`.

Commits, code, comments and documents use British spelling (serialise, colour).
