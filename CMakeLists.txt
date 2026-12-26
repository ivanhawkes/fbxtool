cmake_minimum_required(VERSION 3.28)

project(FbxTool VERSION 2.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# There are no modules to look for.
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

option(FBXTOOL_BUILD_TESTS "Build the tests and register them with CTest" ${PROJECT_IS_TOP_LEVEL})
option(FBXTOOL_WERROR "Treat warnings as errors" OFF)
option(FBXTOOL_STATIC "Link every library into the executable, to run where nothing is installed" OFF)

if(FBXTOOL_STATIC AND WIN32)
	set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
elseif(FBXTOOL_STATIC)
	add_link_options(-static)
	# NixOS keeps the static C library in a folder of its own, which devenv.nix names.
	link_directories($ENV{FBXTOOL_STATIC_LIBC})
endif()

# Linked privately by the project's own targets, so that no flag reaches a dependency. The set is
# Jettison's.
add_library(fbxtool_warnings INTERFACE)
target_compile_options(fbxtool_warnings INTERFACE
	-Wall
	-Wextra
	-Wpedantic
	-Wshadow
	-Wconversion
	-Wsign-conversion
	-Wshorten-64-to-32
	-Wimplicit-int-float-conversion
	-Wnon-virtual-dtor
	-Wextra-semi
	-Winconsistent-missing-destructor-override
	-Wcast-qual
	-Wcast-align
	-Wunreachable-code
	-Wdocumentation
	$<$<BOOL:${FBXTOOL_WERROR}>:-Werror>
)

if(FBXTOOL_BUILD_TESTS)
	enable_testing()
endif()

add_subdirectory(source)

# The archive a release is downloaded as: the tool, with the bone maps beside it.
install(TARGETS fbxtool DESTINATION .)
install(FILES
	LICENSE.md
	mixamo-to-autodesk.yaml
	mixamo-to-metahuman.yaml
	motus-to-metahuman.yaml
	resonance-to-autodesk.yaml
	DESTINATION .
)
string(TOLOWER "${CMAKE_SYSTEM_NAME}-${CMAKE_SYSTEM_PROCESSOR}" platform)
set(CPACK_PACKAGE_FILE_NAME "fbxtool-${PROJECT_VERSION}-${platform}")
if(WIN32)
	set(CPACK_GENERATOR ZIP)
else()
	set(CPACK_GENERATOR TGZ)
	set(CPACK_STRIP_FILES ON)
endif()
include(CPack)
