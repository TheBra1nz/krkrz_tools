#---------------------------------------------------------------------------
# krkrz_tools — 吉里吉里Z の標準ツール群
#
# 各ツールは画面とコマンドラインの両方から同じ処理を呼べる。処理の本体は libs/ の
# 共通ライブラリに置き、GUI と CLI はその薄い入口にする。
# 画面は libs/gui (SDL3 + kzpocket)。
#
#   cmake --preset windows
#   cmake --build --preset windows-rel
#
# 吉里吉里Z 本体のソースは KRKRZ_BASE (krkrz_dev の親フォルダ) から参照する
# (外枠リポジトリ krkrz_android / krkrz_linux と同じ作法)。
#---------------------------------------------------------------------------
cmake_minimum_required(VERSION 3.21)

include(${CMAKE_CURRENT_LIST_DIR}/cmake/KrtGui.cmake)   # KRT_GUI (vcpkg の部品を選ぶので project の前)

# macOS: 動かせる最低の版。指定しないと、ビルドした Mac の版より古い macOS で起動しない。
# vcpkg のライブラリは triplets/ の *-osx.cmake で同じ版に揃える (ほかの OS には影響しない)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "macOS の最低の版")
list(APPEND VCPKG_OVERLAY_TRIPLETS "${CMAKE_CURRENT_LIST_DIR}/triplets")

# Linux: vcpkg の標準の SDL3 は音や日本語入力の機能が切ってあるので、ports/sdl3 を使う
if(VCPKG_TARGET_TRIPLET MATCHES "-linux")
    list(APPEND VCPKG_OVERLAY_PORTS "${CMAKE_CURRENT_LIST_DIR}/ports")
endif()

project(krkrz_tools VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# 配布物を exe 1 本にするため、MSVC のランタイムは静的リンクにする
# (vcpkg の triplet も *-windows-static に揃える。CMakePresets.json)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

if(MSVC)
    add_compile_options(/utf-8 /W3)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS NOMINMAX)
endif()

#---------------------------------------------------------------------------
# 吉里吉里Z 本体のソース (今は任意。TLG / XP3 / .sli などを共通ライブラリへ
# 取り込む段階で必須になる)
#---------------------------------------------------------------------------
if(DEFINED ENV{KRKRZ_BASE})
    cmake_path(SET KRKRZ_BASE "$ENV{KRKRZ_BASE}")
endif()
set(KRKRZ_BASE "${KRKRZ_BASE}" CACHE PATH "krkrz_dev を置いている親フォルダ")
set(KRKRZ_DEV_DIR "${KRKRZ_BASE}/krkrz_dev")
if(KRKRZ_BASE AND EXISTS "${KRKRZ_DEV_DIR}/src/core")
    message(STATUS "krkrz_dev: ${KRKRZ_DEV_DIR}")
else()
    message(STATUS "krkrz_dev: not found (KRKRZ_BASE が未設定。本体ソースを使うツールはまだ無いので続行)")
endif()

#---------------------------------------------------------------------------
# appserve (ブラウザ UI のフレームワーク)
#---------------------------------------------------------------------------
set(APPSERVE_BUILD_APP OFF CACHE BOOL "" FORCE)
add_subdirectory(external/appserve)

#---------------------------------------------------------------------------
# kzpocket (画面。SDL3 + PocketJS) と、その文字を扱う glyphware
#---------------------------------------------------------------------------
if(KRT_GUI_ENABLED)
    set(GLYPHWARE_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(GLYPHWARE_INSTALL OFF CACHE BOOL "" FORCE)
    find_package(SDL3 CONFIG REQUIRED)
    add_subdirectory(external/glyphware EXCLUDE_FROM_ALL)
    add_subdirectory(external/kzpocket EXCLUDE_FROM_ALL)
endif()

# psdparse / clipparse (PSD・CLIP STUDIO の読み込みと合成)
add_subdirectory(external/psdparse EXCLUDE_FROM_ALL)
set(CLIPPARSE_BUILD_CLI OFF CACHE BOOL "" FORCE)
add_subdirectory(external/clipparse EXCLUDE_FROM_ALL)

list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_SOURCE_DIR}/cmake)
include(KrtTool)
include(KrtFindLibrary)
include(KrtLicenses)   # KRT_LICENSES_FILE

#---------------------------------------------------------------------------
# 共通ライブラリとツール
#---------------------------------------------------------------------------
add_subdirectory(libs/app)
add_subdirectory(libs/web)
add_subdirectory(libs/gui)
add_subdirectory(libs/sig)
add_subdirectory(libs/xp3)
add_subdirectory(libs/loop)
add_subdirectory(libs/audio)
add_subdirectory(libs/tlg)
add_subdirectory(libs/image)
if(WIN32)
    # リリーサは Windows のリソース書き換えを使うので Windows 専用
    add_subdirectory(libs/release)
endif()

add_subdirectory(tools/filecheck)
add_subdirectory(tools/sign)
add_subdirectory(tools/xp3)
add_subdirectory(tools/audio)
add_subdirectory(tools/image)
add_subdirectory(tools/loop)
if(WIN32)
    add_subdirectory(tools/release)
endif()

# ライセンス (ツールと同じフォルダに置く)
install(FILES LICENSE DESTINATION "${KRT_INSTALL_BINDIR}" RENAME krkrz_tools_LICENSE.txt)
install(FILES "${KRT_LICENSES_FILE}" DESTINATION "${KRT_INSTALL_BINDIR}")
