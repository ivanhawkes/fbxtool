add_library(fbxtool_fbx STATIC)
add_library(FbxTool::Fbx ALIAS fbxtool_fbx)
target_sources(fbxtool_fbx
	PUBLIC FILE_SET HEADERS BASE_DIRS include FILES
		include/fbxtool/fbx/BoneMap.h
		include/fbxtool/fbx/Document.h
		include/fbxtool/fbx/SceneEdits.h
	PRIVATE
		src/BoneMap.cpp
		src/Document.cpp
		src/SceneEdits.cpp
)
target_link_libraries(fbxtool_fbx PRIVATE ufbx::ufbx yaml-cpp::yaml-cpp fbxtool_warnings)

if(FBXTOOL_BUILD_TESTS)
	add_executable(fbxtool_fbx_tests
		tests/BoneMapTests.cpp
		tests/DocumentTests.cpp
		tests/SceneEditsTests.cpp
	)
	target_compile_definitions(fbxtool_fbx_tests PRIVATE
		FBXTOOL_SAMPLE_DIR="${FBXTOOL_SAMPLE_DIR}"
		FBXTOOL_BONE_MAP_DIR="${PROJECT_SOURCE_DIR}"
	)
	target_link_libraries(fbxtool_fbx_tests PRIVATE
		FbxTool::Fbx ufbx::ufbx doctest::doctest_with_main fbxtool_warnings)
	add_test(NAME fbx COMMAND fbxtool_fbx_tests)
endif()
