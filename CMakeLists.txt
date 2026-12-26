cmake_minimum_required(VERSION 3.28)

project(FbxTool VERSION 2.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(FBXTOOL_BUILD_TESTS "Build the tests and register them with CTest" ${PROJECT_IS_TOP_LEVEL})
option(FBXTOOL_WERROR "Treat warnings as errors" OFF)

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
