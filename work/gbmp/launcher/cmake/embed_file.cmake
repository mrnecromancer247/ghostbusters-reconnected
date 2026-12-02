# Writes a file as a C++ byte array (the launcher's fonts).
# cmake -DINPUT=<file> -DOUTPUT=<file.cpp> -DNAME=<symbol> -P embed_file.cmake
file(READ "${INPUT}" data HEX)
string(LENGTH "${data}" length)
math(EXPR size "${length} / 2")
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${data}")
file(WRITE "${OUTPUT}"
    "#include <cstddef>\n#include <cstdint>\n"
    "alignas(4) extern const uint8_t ${NAME}[] = {${bytes}};\n"
    "extern const size_t ${NAME}_size = ${size};\n")
