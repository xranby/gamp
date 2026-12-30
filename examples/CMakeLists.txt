include_directories(
  ${PROJECT_SOURCE_DIR}/jaulib/include
  ${PROJECT_SOURCE_DIR}/typecast2/include
  ${PROJECT_SOURCE_DIR}/include
  ${CMAKE_CURRENT_BINARY_DIR}/../ports/glutess2/include
)

# These examples use the standard separate compilation
file(GLOB SOURCES_IDIOMATIC_TARGETS RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} "*.cpp")

string( REPLACE ".cpp" "" BASENAMES_IDIOMATIC_TARGETS "${SOURCES_IDIOMATIC_TARGETS}" )

set(TARGETS_USING_GLUTESS2 Primitives02 PrimitivesCobraMK3 Unused)

# ftlc compiles a whole program at a time. Given the library's sources with an example's, it does so in one pass, without
# object files or libgamp_gl.a. glutess2 is a library still, as its C code has warning options of its own.
if(USE_FTLC)
    option(GAMP_EXAMPLES_ONE_PASS "Compile and link each example with the library's sources by one command" ON)
endif()
if(GAMP_EXAMPLES_ONE_PASS)
    get_target_property(ONE_PASS_LIB_SRCS gamp_gl SOURCES)
    get_target_property(ONE_PASS_INCLUDES gamp_gl INCLUDE_DIRECTORIES)
    # As CMake does: before ftlc's own headers, these would hide them.
    list(REMOVE_ITEM ONE_PASS_INCLUDES /usr/include ${CMAKE_CXX_IMPLICIT_INCLUDE_DIRECTORIES})
    list(TRANSFORM ONE_PASS_INCLUDES PREPEND "-I")
    string(TOUPPER "${CMAKE_BUILD_TYPE}" ONE_PASS_CONFIG)
    separate_arguments(ONE_PASS_CXX_FLAGS UNIX_COMMAND "${CMAKE_CXX_FLAGS} ${CMAKE_CXX_FLAGS_${ONE_PASS_CONFIG}}")
    separate_arguments(ONE_PASS_LINK_FLAGS UNIX_COMMAND "${CMAKE_EXE_LINKER_FLAGS} ${CMAKE_CXX_STANDARD_LIBRARIES}")
    # No example uses all there is in the library.
    list(APPEND ONE_PASS_CXX_FLAGS ${CMAKE_CXX${CMAKE_CXX_STANDARD}_EXTENSION_COMPILE_OPTION} ${gamp_CXX_FLAGS} -Wno-unused-function -Wno-unused-field)
endif()

set( SDL_TARGETS_IDIOMATIC_TARGETS "" )
set( ONE_PASS_PROGRAMS "" )
set( SDL_TARGETS_IDIOMATIC_FILES "" )
foreach( name ${BASENAMES_IDIOMATIC_TARGETS} )
    set(target ${name})
    if(GAMP_EXAMPLES_ONE_PASS)
        set(program ${CMAKE_CURRENT_BINARY_DIR}/${target})
        set(${target}_LIBS ${SDL2_GL_LIBS} ${CMAKE_THREAD_LIBS_INIT})
        list(TRANSFORM ${target}_LIBS PREPEND "-l" REGEX "^[^-/]")
        set(tess "")
        if (${target} IN_LIST TARGETS_USING_GLUTESS2)
            set(tess $<TARGET_FILE:glutess2>)
        endif()
        add_custom_command(OUTPUT ${program}
            COMMAND ${CMAKE_CXX_COMPILER} ${ONE_PASS_CXX_FLAGS} ${ONE_PASS_INCLUDES} -MMD -MF ${program}.d -MT ${program}
                    ${CMAKE_CURRENT_SOURCE_DIR}/${name}.cpp ${ONE_PASS_LIB_SRCS}
                    ${ONE_PASS_LINK_FLAGS} ${gamp_EXE_LINKER_FLAGS} ${${target}_LIBS} ${tess} -o ${program}
            DEPENDS ${name}.cpp ${ONE_PASS_LIB_SRCS} ${CMAKE_CXX_COMPILER} ${tess}
            DEPFILE ${program}.d
            COMMENT "Compiling and linking ${target} in one pass" VERBATIM)
        add_custom_target(${target} ALL DEPENDS ${program})
        list(APPEND ONE_PASS_PROGRAMS ${program})
        message(STATUS "${target} in one pass, libs: ${${target}_LIBS} ${tess}")
        continue()
    endif()
    set( SDL_TARGETS_IDIOMATIC_TARGETS "${SDL_TARGETS_IDIOMATIC_TARGETS};${target}" )
    add_executable(${target} ${name}.cpp)
    target_compile_options(${target} PUBLIC ${gamp_CXX_FLAGS})
    if (DEFINED EMSCRIPTEN)
        # Launch html from CMAKE_CURRENT_SOURCE_DIR -> CMAKE_CURRENT_BINARY_DIR
        if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/${name}.html)
            configure_file(${name}.html ${name}.html COPYONLY)
        else()
            set (APP_NAME ${name})
            configure_file(HTMLLauncher01.html ${name}.html)
            unset (APP_NAME)
        endif()
        file(COPY ${PROJECT_SOURCE_DIR}/resources DESTINATION ${CMAKE_CURRENT_BINARY_DIR})
        # configure_file(${PROJECT_SOURCE_DIR}/resources/fonts/freefont/FreeSansBold.ttf resources/fonts/freefont/FreeSansBold.ttf COPYONLY)
        set( SDL_TARGETS_IDIOMATIC_FILES "${SDL_TARGETS_IDIOMATIC_FILES};${CMAKE_CURRENT_BINARY_DIR}/${name}.wasm;${CMAKE_CURRENT_BINARY_DIR}/${name}.html;${CMAKE_CURRENT_SOURCE_DIR}/style.css" )
        target_link_options(${target} PUBLIC ${gamp_EXE_LINKER_FLAGS} "--embed-file=resources")
        # A light typeface for the greeting, if this computer has it. Its license, the SIL Open Font License, allows that.
        set(lato /usr/share/fonts/truetype/lato/Lato-Light.ttf)
        if(${name} STREQUAL NewYear2027 AND EXISTS ${lato})
            target_link_options(${target} PUBLIC "SHELL:--embed-file ${lato}@${lato}")
        endif()
    else()
        target_link_options(${target} PUBLIC ${gamp_EXE_LINKER_FLAGS})
    endif()
    set(${target}_LIBS "gamp_gl" ${SDL2_GL_LIBS} ${CMAKE_THREAD_LIBS_INIT})
    if (${target} IN_LIST TARGETS_USING_GLUTESS2)
      set(${target}_LIBS ${${target}_LIBS} "glutess2")
    endif()
    message(STATUS "${target} libs: ${${target}_LIBS}")
    target_link_libraries(${target} ${${target}_LIBS})
endforeach()

if(ONE_PASS_PROGRAMS)
    install(PROGRAMS ${ONE_PASS_PROGRAMS} DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()
install(TARGETS ${SDL_TARGETS_IDIOMATIC_TARGETS} RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES ${SDL_TARGETS_IDIOMATIC_FILES} DESTINATION ${CMAKE_INSTALL_BINDIR})
install(DIRECTORY ${PROJECT_SOURCE_DIR}/resources/examples DESTINATION ${CMAKE_INSTALL_DATADIR}/gamp)
install(DIRECTORY ${PROJECT_SOURCE_DIR}/resources/demos DESTINATION ${CMAKE_INSTALL_DATADIR}/gamp)
