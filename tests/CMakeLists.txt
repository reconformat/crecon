# wallwritetest is a white-box test: it includes crecon_impl.h
add_executable(wallwritetest wallwritetest.c)
target_link_libraries(wallwritetest PRIVATE crecon::crecon)
target_include_directories(wallwritetest PRIVATE ${PROJECT_SOURCE_DIR}/crecon)
if(MSVC)
  target_compile_definitions(wallwritetest PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()
add_test(NAME wallwritetest COMMAND wallwritetest WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
if(WIN32 AND BUILD_SHARED_LIBS)
  # Find crecon.dll and msgpack-c.dll
  set_tests_properties(wallwritetest PROPERTIES
    ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:crecon>;PATH=path_list_prepend:$<TARGET_FILE_DIR:msgpack-c>")
endif()

add_executable(str8test str8test.c)
target_link_libraries(str8test PRIVATE crecon::crecon)
if(MSVC)
  target_compile_definitions(str8test PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()
add_test(NAME str8test COMMAND str8test WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})

# A consumer built against the installed package (find_package and pkg-config)
add_test(NAME install-consumer
  COMMAND ${CMAKE_COMMAND}
    -DCRECON_BUILD_DIR=${PROJECT_BINARY_DIR}
    -DCRECON_SOURCE_DIR=${PROJECT_SOURCE_DIR}
    -DCRECON_CONFIG=$<CONFIG>
    -DCRECON_GENERATOR=${CMAKE_GENERATOR}
    -DCRECON_C_COMPILER=${CMAKE_C_COMPILER}
    -DCRECON_SHARED=${BUILD_SHARED_LIBS}
    "-DCRECON_PREFIX_PATH=${CMAKE_PREFIX_PATH}"
    "-DCRECON_MSGPACK_DIR=${msgpack-c_DIR}"
    -P ${CMAKE_CURRENT_SOURCE_DIR}/consumer/run.cmake)
