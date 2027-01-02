# What needs no network runs with ctest. tests/lab.sh runs whole programs on a
# made-up network, and needs Docker.
add_executable(test_text test_text.c ../shared/text.c)
target_include_directories(test_text PRIVATE ../shared)

# Three machines in one program, with the small store of a classic Mac, so that
# it fills up
foreach(i 0 1 2)
    add_library(chat_copy${i} OBJECT chat_copy.c)
    target_compile_definitions(chat_copy${i} PRIVATE COPY=${i} CSEND_CLASSIC)
    target_include_directories(chat_copy${i} PRIVATE ../shared
        $<TARGET_PROPERTY:peertalk,INTERFACE_INCLUDE_DIRECTORIES>
        $<TARGET_PROPERTY:clog,INTERFACE_INCLUDE_DIRECTORIES>)
    target_compile_options(chat_copy${i} PRIVATE -std=c89 -pedantic ${WARNINGS})
endforeach()
add_executable(test_chat test_chat.c ../shared/text.c
    $<TARGET_OBJECTS:chat_copy0> $<TARGET_OBJECTS:chat_copy1> $<TARGET_OBJECTS:chat_copy2>)
target_compile_definitions(test_chat PRIVATE CSEND_CLASSIC)
target_include_directories(test_chat PRIVATE ../shared
    $<TARGET_PROPERTY:peertalk,INTERFACE_INCLUDE_DIRECTORIES>)
target_link_libraries(test_chat PRIVATE clog)

add_executable(test_input test_input.c ../posix/input.c)
target_include_directories(test_input PRIVATE ../posix)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_executable(lab lab.c)
    set(LAB lab)
endif()

foreach(name test_text test_chat test_input ${LAB})
    set_target_properties(${name} PROPERTIES C_STANDARD 99)
    target_compile_options(${name} PRIVATE ${WARNINGS})
endforeach()

add_test(NAME text COMMAND test_text)
add_test(NAME chat COMMAND test_chat 500)
add_test(NAME typing COMMAND test_input)

# csend plays its part by itself, for machines nobody sits at
add_executable(csend-part part/part_posix.c part/part.c ../posix/clock.c ../posix/input.c
    ../posix/screen_words.c ../shared/chat.c ../shared/text.c)
target_include_directories(csend-part PRIVATE ../shared ../posix)
target_link_libraries(csend-part PRIVATE peertalk clog)
target_compile_options(csend-part PRIVATE ${WARNINGS})
