# cmake -DINPUT=file -DOUTPUT=file.inc -DNAME=symbol -P embed_file.cmake
# Writes `INPUT` as a C array: static const unsigned char NAME[] = {...};
file(READ "${INPUT}" hex HEX)
string(LENGTH "${hex}" len)
math(EXPR size "${len} / 2")
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${hex}")
string(REGEX REPLACE "((0x..,){32})" "\\1\n" bytes "${bytes}")
file(WRITE "${OUTPUT}" "static const unsigned char ${NAME}[${size}] = {\n${bytes}\n};\n")
