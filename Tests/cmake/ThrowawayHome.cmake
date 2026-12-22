# No test writes into the home folder of whoever runs it: before a project is saved, bounces go to Documents/Aestra/Renders, and
# the suite had left thousands of files in a real one. Include this last in a directory: it covers every test registered there.
file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/test-home)
get_property(aestra_tests_here DIRECTORY PROPERTY TESTS)
if(aestra_tests_here)
    set_property(TEST ${aestra_tests_here} APPEND PROPERTY ENVIRONMENT "HOME=${CMAKE_BINARY_DIR}/test-home")
endif()
