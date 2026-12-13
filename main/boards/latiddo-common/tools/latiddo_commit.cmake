# Writes latiddo_commit.h with the firmware's commit («Contar un fallo», 0.6.13):
#   #define LATIDDO_COMMIT "abc1234"
# Run at every build by main/CMakeLists.txt (a custom target): the file is only rewritten when the
# commit changes, so an incremental build recompiles what includes it then and only then.
#   cmake -DOUT=<file> -DSRC=<a folder in the repository> -P latiddo_commit.cmake
execute_process(COMMAND git rev-parse --short=7 HEAD
                WORKING_DIRECTORY ${SRC}
                OUTPUT_VARIABLE commit
                OUTPUT_STRIP_TRAILING_WHITESPACE
                ERROR_QUIET
                RESULT_VARIABLE result)
if(NOT result EQUAL 0 OR commit STREQUAL "")
    set(commit "unknown")
endif()
set(text "// Generated at build time by tools/latiddo_commit.cmake: do not edit.\n#define LATIDDO_COMMIT \"${commit}\"\n")
set(old "")
if(EXISTS ${OUT})
    file(READ ${OUT} old)
endif()
if(NOT old STREQUAL text)
    file(WRITE ${OUT} "${text}")
endif()
