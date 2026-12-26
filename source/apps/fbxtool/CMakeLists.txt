add_executable(fbxtool main.cpp)
target_link_libraries(fbxtool PRIVATE FbxTool::Fbx ufbx::ufbx fbxtool_warnings)

if(FBXTOOL_BUILD_TESTS)
	add_executable(fbxtool_cli_tests tests/CommandLineTests.cpp)
	target_compile_definitions(fbxtool_cli_tests PRIVATE
		FBXTOOL_PATH="$<TARGET_FILE:fbxtool>"
		FBXTOOL_SAMPLE_DIR="${FBXTOOL_SAMPLE_DIR}"
	)
	target_link_libraries(fbxtool_cli_tests PRIVATE doctest::doctest_with_main fbxtool_warnings)
	add_dependencies(fbxtool_cli_tests fbxtool)
	add_test(NAME cli COMMAND fbxtool_cli_tests)
endif()
