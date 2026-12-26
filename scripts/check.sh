#!/usr/bin/env bash
#
# Holds the tree to docs/coding-standards.md: file names, formatting, a build with warnings as
# errors, the tests, and clang-tidy. Run it before every commit, inside the devenv shell.
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."

list() { git ls-files --cached --others --exclude-standard -- "$@" | while read -r file; do [ -f "$file" ] && echo "$file"; done; }

mapfile -t sources < <(list 'source/*.cpp' 'source/*.h')
mapfile -t units < <(list 'source/*.cpp')

misnamed="$(printf '%s\n' "${sources[@]}" | grep -vE '/([A-Z][A-Za-z0-9]*\.(cpp|h)|main\.cpp)$' || true)"
misnamed+="$(list '*.yaml' '*.txt' '*.sh' 'docs/*.md' | grep -vE '(^|/)([a-z0-9]+([-.][a-z0-9]+)*|CMakeLists|README)\.[a-z]+$' || true)"
if [ -n "$misnamed" ]; then
	printf 'check: misnamed (docs/coding-standards.md, "Naming"):\n%s\n' "$misnamed" >&2
	exit 1
fi

clang-format --dry-run -Werror -- "${sources[@]}"

cmake --preset clang-debug -DFBXTOOL_WERROR=ON
cmake --build --preset clang-debug
ctest --test-dir build/clang-debug --output-on-failure

printf '%s\0' "${units[@]}" | xargs -0 -P "$(nproc)" -n 1 clang-tidy --quiet -p build/clang-debug
echo "check: passed"
