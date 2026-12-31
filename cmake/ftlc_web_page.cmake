# Writes what a web page by ftlc needs beside its .wasm, see examples/CMakeLists.txt: APP_NAME.html, APP_NAME.js, which is
# GLUE with the names of the files the program can open, and those files.
#   cmake -DAPP_NAME=.. -DHTML=.. -DGLUE=.. -DRESOURCES=.. -DTO=.. -P ftlc_web_page.cmake

file(GLOB_RECURSE found RELATIVE ${RESOURCES} ${RESOURCES}/*)
set(lines "")
foreach(name ${found})
    # The greeting has its shaders in itself.
    if(name MATCHES "\\.(ttf|otf|vp|fp|glsl|png)$" AND NOT (APP_NAME STREQUAL NewYear2027 AND NOT name MATCHES "ttf$")
       OR APP_NAME STREQUAL NewYear2027 AND name MATCHES "newyear2027/")
        configure_file(${RESOURCES}/${name} ${TO}/resources/${name} COPYONLY)
        string(APPEND lines "  \"resources/${name}\": \"resources/${name}\",\n")
    endif()
endforeach()

# Whoever gives a font to others gives its license, too.
configure_file(${RESOURCES}/fonts/freefont/COPYING ${TO}/resources/fonts/freefont/COPYING COPYONLY)

# A light typeface for the greeting, if this computer has it. Its license, the SIL Open Font License, allows that.
set(lato /usr/share/fonts/truetype/lato/Lato-Light.ttf)
if(APP_NAME STREQUAL NewYear2027 AND EXISTS ${lato})
    configure_file(${lato} ${TO}/resources/fonts/lato/Lato-Light.ttf COPYONLY)
    if(EXISTS /usr/share/doc/fonts-lato/copyright)
        configure_file(/usr/share/doc/fonts-lato/copyright ${TO}/resources/fonts/lato/OFL.txt COPYONLY)
    endif()
    string(APPEND lines "  \"usr/share/fonts/truetype/lato/Lato-Light.ttf\": \"resources/fonts/lato/Lato-Light.ttf\",\n")
endif()

file(READ ${GLUE} glue)
file(WRITE ${TO}/${APP_NAME}.js "globalThis.FTLC_FILES = {\n${lines}};\n" "${glue}")
configure_file(${HTML} ${TO}/${APP_NAME}.html @ONLY)
