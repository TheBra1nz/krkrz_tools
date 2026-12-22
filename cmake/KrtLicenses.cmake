#---------------------------------------------------------------------------
# ツールに入っているソフトウェアの使用許諾を 1 つのテキストに集める
#
# 結果: KRT_LICENSES_FILE (UTF-8、改行は LF)。exe に埋め込んで --licenses で表示し、
# cmake --install で exe と同じフォルダにも置く。
#
# 本文は入っている部品のソース (submodule・vcpkg・FetchContent) から取る。PocketJS と
# その Rust のクレートの分だけは、集めるのに cargo が要るので licenses/pocketjs.txt に
# 書き出してある。PocketJS の版を上げたら作り直す (docs/gui.md)。
#
# 部品を増やしたらここへ足すこと。見つからなければ configure を失敗させる
# (使用許諾の抜けた exe を黙って作らないため)。
#---------------------------------------------------------------------------
set(KRT_LICENSES_FILE "${CMAKE_BINARY_DIR}/krkrz_tools_licenses.txt")

set(_krt_bar "==============================================================================")
set(_krt_licenses "")

function(_krt_license name url file)
    if(NOT EXISTS "${file}")
        message(FATAL_ERROR "krkrz_tools: ${name} の使用許諾がありません: ${file}")
    endif()
    file(READ "${file}" _text)
    string(REPLACE "\r\n" "\n" _text "${_text}")
    set(_krt_licenses "${_krt_licenses}${_krt_bar}\n${name}\n${url}\n${_krt_bar}\n\n${_text}\n\n" PARENT_SCOPE)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${file}")
endfunction()

set(_ext "${CMAKE_CURRENT_SOURCE_DIR}/external")
set(_share "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/share")

_krt_license("krkrz_tools" "https://github.com/wamsoft/krkrz_tools" "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE")
_krt_license("appserve"    "https://github.com/wamsoft/appserve"    "${_ext}/appserve/LICENSE")
_krt_license("psdparse"    "https://github.com/wamsoft/psdparse"    "${_ext}/psdparse/LICENSE")
_krt_license("clipparse"   "https://github.com/wamsoft/clipparse"   "${_ext}/clipparse/LICENSE")
string(APPEND _krt_licenses "${_krt_bar}\nSQLite\nhttps://www.sqlite.org/\n${_krt_bar}\n\nSQLite is in the public domain. https://www.sqlite.org/copyright.html\n\n")
_krt_license("LibTomCrypt"   "https://github.com/libtom/libtomcrypt"         "${_share}/libtomcrypt/copyright")
_krt_license("LibTomMath"    "https://github.com/libtom/libtommath"          "${_share}/libtommath/copyright")
_krt_license("zlib"          "https://zlib.net/"                             "${_share}/zlib/copyright")
_krt_license("libogg"        "https://xiph.org/ogg/"                         "${_share}/libogg/copyright")
_krt_license("libvorbis"     "https://xiph.org/vorbis/"                      "${_share}/libvorbis/copyright")
_krt_license("Opus"          "https://opus-codec.org/"                       "${_share}/opus/copyright")
_krt_license("opusfile"      "https://opus-codec.org/"                       "${_share}/opusfile/copyright")
_krt_license("libopusenc"    "https://opus-codec.org/"                       "${_share}/libopusenc/copyright")
_krt_license("libebur128"    "https://github.com/jiixyj/libebur128"          "${_share}/libebur128/copyright")
_krt_license("libpng"        "http://www.libpng.org/pub/png/libpng.html"     "${_share}/libpng/copyright")
_krt_license("libjpeg-turbo" "https://libjpeg-turbo.org/"                    "${_share}/libjpeg-turbo/copyright")
if(KRT_GUI_ENABLED)
    _krt_license("kzpocket"   "https://github.com/wamsoft/kzpocket"           "${_ext}/kzpocket/LICENSE")
    _krt_license("glyphware"  "https://github.com/wamsoft/glyphware"          "${_ext}/glyphware/LICENSE")
    _krt_license("QuickJS-NG" "https://github.com/quickjs-ng/quickjs"         "${_ext}/kzpocket/external/quickjs-ng/LICENSE")
    _krt_license("SDL"        "https://www.libsdl.org/"                       "${_share}/sdl3/copyright")
    _krt_license("FreeType"   "https://freetype.org/"                         "${_share}/freetype/copyright")
    _krt_license("HarfBuzz"   "https://harfbuzz.github.io/"                   "${_share}/harfbuzz/copyright")
    FetchContent_GetProperties(sheenbidi)
    FetchContent_GetProperties(picojson)
    _krt_license("SheenBidi"  "https://github.com/Tehreer/SheenBidi"          "${sheenbidi_SOURCE_DIR}/LICENSE")
    _krt_license("PicoJSON"   "https://github.com/kazuho/picojson"            "${picojson_SOURCE_DIR}/LICENSE")
    file(READ "${CMAKE_CURRENT_SOURCE_DIR}/licenses/pocketjs.txt" _text)
    string(APPEND _krt_licenses "${_text}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/licenses/pocketjs.txt")
endif()
file(CONFIGURE OUTPUT "${KRT_LICENSES_FILE}" CONTENT "${_krt_licenses}" @ONLY NEWLINE_STYLE LF)
