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
        if(${name} STREQUAL TechStack)
            foreach(weight Regular Black)
                set(lato /usr/share/fonts/truetype/lato/Lato-${weight}.ttf)
                if(EXISTS ${lato})
                    target_link_options(${target} PUBLIC "SHELL:--embed-file ${lato}@${lato}")
                endif()
            endforeach()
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

# And each as a web page, by the ftlc that makes WebAssembly, in one pass as well: gamp, the example, what it stands on and
# ../web, which is SDL2 and OpenGL ES for a page. That takes a second or two, and neither Emscripten nor clang.
if(GAMP_EXAMPLES_ONE_PASS AND NOT CMAKE_CROSSCOMPILING)
    option(GAMP_EXAMPLES_WEB "Compile each example for the web, too" ON)
endif()
if(GAMP_EXAMPLES_WEB)
    set(FTLC_WASM ${PROJECT_SOURCE_DIR}/ftlc/build/cross/wasm32/ftlc)
    set(WEB_DIR ${PROJECT_BINARY_DIR}/web)
    set(WEB_SRC ${PROJECT_SOURCE_DIR}/web)
    add_custom_command(OUTPUT ${FTLC_WASM}
        COMMAND ${PROJECT_SOURCE_DIR}/scripts/bootstrap-ftlc-wasm.sh
        COMMAND ${CMAKE_COMMAND} -E touch ${FTLC_WASM}
        DEPENDS ${CMAKE_CXX_COMPILER} ${PROJECT_SOURCE_DIR}/scripts/bootstrap-ftlc-wasm.sh
        COMMENT "Compiling the ftlc for WebAssembly" VERBATIM)
    add_custom_target(ftlc-wasm DEPENDS ${FTLC_WASM})
    get_target_property(WEB_TESS_SRCS glutess2 SOURCES)
    get_target_property(WEB_TESS_INCLUDES glutess2 INCLUDE_DIRECTORIES)
    list(REMOVE_ITEM WEB_TESS_INCLUDES /usr/include ${CMAKE_CXX_IMPLICIT_INCLUDE_DIRECTORIES})
    list(TRANSFORM WEB_TESS_INCLUDES PREPEND "-I")
    separate_arguments(WEB_FLAGS UNIX_COMMAND "${CMAKE_CXX_FLAGS_${ONE_PASS_CONFIG}}")
    file(MAKE_DIRECTORY ${WEB_DIR})
    # TechStack has a compiler in its page: ftlc, compiled by itself to WebAssembly. That takes a minute, and 1.5 GB of memory.
    set(FTLC_DIR ${PROJECT_SOURCE_DIR}/ftlc)
    add_custom_command(OUTPUT ${WEB_DIR}/ftlc.wasm
        COMMAND ${FTLC_WASM} -std=c++23 -O2 -w -Wl,-s -DFTL_ARCH_WASM32 -DFTL_OS_WASI -I${FTLC_DIR}/src -I${FTLC_DIR}/build/cross/wasm32/gen
                ${FTLC_DIR}/src/unity.cpp -o ${WEB_DIR}/ftlc.wasm
        DEPENDS ${FTLC_WASM} ftlc-wasm
        COMMENT "Compiling ftlc to WebAssembly by itself" VERBATIM)
    configure_file(${WEB_SRC}/ftlc_compiler.js ${WEB_DIR}/ftlc_compiler.js COPYONLY)
    file(GLOB_RECURSE WEB_RESOURCES CONFIGURE_DEPENDS ${PROJECT_SOURCE_DIR}/resources/*)
    foreach(name ${BASENAMES_IDIOMATIC_TARGETS})
        set(page ${WEB_DIR}/${name})
        set(tess "")
        if(${name} IN_LIST TARGETS_USING_GLUTESS2)
            set(tess ${WEB_TESS_INCLUDES} ${WEB_TESS_SRCS})
        endif()
        set(html ${CMAKE_CURRENT_SOURCE_DIR}/${name}.html)
        if(NOT EXISTS ${html})
            set(html ${CMAKE_CURRENT_SOURCE_DIR}/HTMLLauncher01.html)
        endif()
        # The native build has all warnings.
        add_custom_command(OUTPUT ${page}.wasm
            COMMAND ${FTLC_WASM} ${WEB_FLAGS} -w -Wl,-s -fmacro-prefix-map=${PROJECT_SOURCE_DIR}/=/ -D__EMSCRIPTEN__ -include ${WEB_SRC}/include/ftlc_web.h -I${WEB_SRC}/include
                    ${ONE_PASS_INCLUDES} -MMD -MF ${page}.d -MT ${page}.wasm
                    ${CMAKE_CURRENT_SOURCE_DIR}/${name}.cpp ${WEB_SRC}/ftlc_web.cpp ${ONE_PASS_LIB_SRCS} ${tess} -o ${page}.wasm
            DEPENDS ${name}.cpp ${WEB_SRC}/ftlc_web.cpp ${WEB_SRC}/include/ftlc_web.h ${ONE_PASS_LIB_SRCS} ${FTLC_WASM} ftlc-wasm
            DEPFILE ${page}.d
            COMMENT "Compiling ${name} for the web in one pass" VERBATIM)
        add_custom_command(OUTPUT ${page}.js ${page}.html
            COMMAND ${CMAKE_COMMAND} -DAPP_NAME=${name} -DHTML=${html} -DGLUE=${WEB_SRC}/ftlc_web.js -DRESOURCES=${PROJECT_SOURCE_DIR}/resources
                    -DTO=${WEB_DIR} -P ${PROJECT_SOURCE_DIR}/cmake/ftlc_web_page.cmake
            DEPENDS ${html} ${WEB_SRC}/ftlc_web.js ${PROJECT_SOURCE_DIR}/cmake/ftlc_web_page.cmake ${WEB_RESOURCES} VERBATIM)
        set(compiler "")
        if(${name} STREQUAL TechStack)
            set(compiler ${WEB_DIR}/ftlc.wasm)
        endif()
        add_custom_target(${name}-web ALL DEPENDS ${page}.wasm ${page}.js ${page}.html ${compiler})
    endforeach()
    configure_file(${WEB_SRC}/index.html ${WEB_DIR}/index.html COPYONLY)
    configure_file(${WEB_SRC}/example.html ${WEB_DIR}/example.html COPYONLY)
    # By Jausoft: "Direct video URL, download and share", https://jausoft.com/blog/2023/08/19/jogamp-2-5-0-released/
    configure_file(${WEB_SRC}/films/20230818-JogAmp-2_5_0.mp4 ${WEB_DIR}/films/20230818-JogAmp-2_5_0.mp4 COPYONLY)
    # What the pages are made of, and under which licenses
    configure_file(${WEB_SRC}/duke.txt ${WEB_DIR}/licenses/duke.txt COPYONLY)
    configure_file(${PROJECT_SOURCE_DIR}/COPYING ${WEB_DIR}/licenses/gamp.txt COPYONLY)
    configure_file(${PROJECT_SOURCE_DIR}/jaulib/COPYING ${WEB_DIR}/licenses/jaulib.txt COPYONLY)
    configure_file(${PROJECT_SOURCE_DIR}/typecast2/COPYING ${WEB_DIR}/licenses/typecast2.txt COPYONLY)
    configure_file(${PROJECT_SOURCE_DIR}/ftlc/LICENSE ${WEB_DIR}/licenses/ftlc.txt COPYONLY)
    install(DIRECTORY ${WEB_DIR} DESTINATION ${CMAKE_INSTALL_DATADIR}/gamp PATTERN "*.d" EXCLUDE)
endif()

if(ONE_PASS_PROGRAMS)
    install(PROGRAMS ${ONE_PASS_PROGRAMS} DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()
install(TARGETS ${SDL_TARGETS_IDIOMATIC_TARGETS} RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES ${SDL_TARGETS_IDIOMATIC_FILES} DESTINATION ${CMAKE_INSTALL_BINDIR})
install(DIRECTORY ${PROJECT_SOURCE_DIR}/resources/examples DESTINATION ${CMAKE_INSTALL_DATADIR}/gamp)
install(DIRECTORY ${PROJECT_SOURCE_DIR}/resources/demos DESTINATION ${CMAKE_INSTALL_DATADIR}/gamp)
