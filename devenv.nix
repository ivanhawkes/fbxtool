{ pkgs, config, ... }:

{
  # Enable dotenv support for loading environment variables from a .env file.
  dotenv.enable = true;

  # Use a complete, consistent LLVM 21 toolchain.
  stdenv = pkgs.llvmPackages_21.stdenv;

  packages = with pkgs; [
    # Git and repository management
    git
    git-lfs
    github-cli

    # Node and PNPM added directly via standard system package attributes
    nodejs_24
    pnpm

    # Build tools
    llvmPackages_21.clang
    llvmPackages_21.clang-tools
    cmake
    ninja
    pkg-config
    ccache # Compiler cache: CMake compiles through it when it is on the PATH (JETTISON_CCACHE)
    shellcheck

    # Go programming language.
    go

    # Useful command-line utilities for searching, filtering, and viewing files.
    ripgrep
    fd
    fzf
    bat
    eza
    tree
    jq
    yq-go

    # Retrieve files from the internet.
    wget
    curl

    # Python tooling (version-agnostic CLIs; the interpreter comes from languages.python)
    uv
    ruff
    black
    mypy
  ];

  # The static C library, for the release preset alone. It is not in packages, where ordinary builds would
  # find it before the shared one.
  env.FBXTOOL_STATIC_LIBC = "${pkgs.glibc.static}/lib";

  delta.enable = true;

  languages.cplusplus.enable = true;

  languages.python = {
    enable = true;
    package = pkgs.python314.withPackages (ps: [
      ps.numpy
      ps.pillow
      ps.pytest
      ps.ipython
      ps.jsonschema # scripts/kanban.py
      ps.pyyaml # scripts/kanban.py
    ]);
  };
}
