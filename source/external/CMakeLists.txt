include(FetchContent)

# Every third-party dependency, pinned to a release by the hash of its archive.
set(BUILD_SHARED_LIBS OFF)

# Reads FBX: every version, binary and ASCII. MIT or public domain. Chosen over Assimp, which
# rebuilds a scene in its own form and loses pre-rotations and curve tangents on the way back out.
# It ships as one source file with no build of its own.
FetchContent_Declare(
	ufbx
	URL https://github.com/ufbx/ufbx/archive/refs/tags/v0.25.0.tar.gz
	URL_HASH SHA256=1520332d3d01cdcaf1b2a6856d619084ac23cc9bde2dfbc9871e1665d9622775
)
FetchContent_MakeAvailable(ufbx)
add_library(ufbx STATIC "${ufbx_SOURCE_DIR}/ufbx.c")
add_library(ufbx::ufbx ALIAS ufbx)
target_include_directories(ufbx SYSTEM PUBLIC "${ufbx_SOURCE_DIR}")

# The files ufbx tests itself on, written by Maya, 3ds Max and Blender, which the tests read too.
set(FBXTOOL_SAMPLE_DIR "${ufbx_SOURCE_DIR}/data" PARENT_SCOPE)

# Reads the bone maps. MIT. The library and release Jettison uses.
block()
	set(YAML_CPP_BUILD_TOOLS OFF)
	set(YAML_CPP_BUILD_TESTS OFF)
	set(YAML_CPP_INSTALL OFF)
	FetchContent_Declare(
		yaml-cpp
		URL https://github.com/jbeder/yaml-cpp/archive/refs/tags/yaml-cpp-0.9.0.tar.gz
		URL_HASH SHA256=25cb043240f828a8c51beb830569634bc7ac603978e0f69d6b63558dadefd49a
		SYSTEM
		EXCLUDE_FROM_ALL
	)
	FetchContent_MakeAvailable(yaml-cpp)

	# Its licence goes with every copy. ufbx is taken as public domain, which asks for none.
	install(FILES "${yaml-cpp_SOURCE_DIR}/LICENSE" DESTINATION licences RENAME yaml-cpp.txt)
endblock()

# Unit tests. MIT. The library and release Jettison uses.
if(FBXTOOL_BUILD_TESTS)
	block()
		set(DOCTEST_WITH_TESTS OFF)
		set(DOCTEST_NO_INSTALL ON)
		FetchContent_Declare(
			doctest
			URL https://github.com/doctest/doctest/archive/refs/tags/v2.5.3.tar.gz
			URL_HASH SHA256=174ebc4e769928959614789c5b4e9c3d0a0f81a62bb608756b127bfebfb21331
			SYSTEM
			EXCLUDE_FROM_ALL
		)
		FetchContent_MakeAvailable(doctest)
	endblock()
endif()
