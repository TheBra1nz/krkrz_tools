# ファイルを C++ の配列にする (libs/gui が UI のパッケージを exe に埋め込むのに使う)
#   cmake -DIN=<ファイル> -DOUT=<出力.cpp> -DNAME=<配列の名前> -P KrtEmbed.cmake
file(READ "${IN}" _hex HEX)
file(SIZE "${IN}" _size)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," _bytes "${_hex}")
# 1 行が長すぎるとコンパイラが読めないので、適当に折る
string(REGEX REPLACE "((0x[0-9a-f][0-9a-f],)(0x[0-9a-f][0-9a-f],)(0x[0-9a-f][0-9a-f],)(0x[0-9a-f][0-9a-f],)(0x[0-9a-f][0-9a-f],)(0x[0-9a-f][0-9a-f],)(0x[0-9a-f][0-9a-f],)(0x[0-9a-f][0-9a-f],))" "\\1\n" _bytes "${_bytes}")
file(WRITE "${OUT}" "#include <cstddef>\nextern const unsigned char ${NAME}[];\nextern const size_t ${NAME}_size;\nconst unsigned char ${NAME}[] = {\n${_bytes}\n};\nconst size_t ${NAME}_size = ${_size};\n")
