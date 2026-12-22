#---------------------------------------------------------------------------
# 画面 (libs/gui) を入れるかを決める。vcpkg の部品の選択にも使うので project() の前に読む
#
#   KRT_GUI = AUTO … 作れる環境なら画面を入れる。無理なら知らせて CLI だけの exe を作る (既定)
#             ON   … 画面を作れなければ configure を失敗させる (配布物のビルド用)
#             OFF  … CLI だけ
#
# 画面には PocketJS の C SDK (kzpocket が使う) が要る。KZPOCKET_SDK_DIR に作成済みのものを渡すか、
# 渡さなければ configure 中に作る (bun と cargo が要る。初回は数分)。
# 対応するのは x64 の Windows (MSVC) と、x64 / arm64 の Linux・macOS。
#
# 結果: KRT_GUI_ENABLED
#---------------------------------------------------------------------------
set(KRT_GUI "AUTO" CACHE STRING "ツールに画面を入れるか (AUTO / ON / OFF)")
set_property(CACHE KRT_GUI PROPERTY STRINGS AUTO ON OFF)

function(_krt_gui_problem out)
    set(${out} "" PARENT_SCOPE)
    if(NOT VCPKG_TARGET_TRIPLET MATCHES "^(x64-windows|x64-linux|arm64-linux|x64-osx|arm64-osx)")
        set(${out} "この環境 (VCPKG_TARGET_TRIPLET=${VCPKG_TARGET_TRIPLET}) 向けの PocketJS SDK は作れません" PARENT_SCOPE)
        return()
    endif()
    foreach(_dir external/kzpocket external/glyphware)
        if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${_dir}/CMakeLists.txt")
            set(${out} "${_dir} がありません (git submodule update --init)" PARENT_SCOPE)
            return()
        endif()
    endforeach()
    # 作成済みの SDK (前の configure で作ったものを含む) があれば bun と cargo は要らない
    foreach(_dir "${KZPOCKET_SDK_DIR}" "${CMAKE_BINARY_DIR}/pocket-sdk")
        file(GLOB _lib "${_dir}/lib/*/pocket_runtime.lib" "${_dir}/lib/*/libpocket_runtime.a")
        if(_dir AND _lib)
            return()
        endif()
    endforeach()
    find_program(KZPOCKET_BUN NAMES bun bun.exe HINTS "$ENV{HOME}/.bun/bin" "$ENV{USERPROFILE}/.bun/bin")
    find_program(KZPOCKET_CARGO NAMES cargo cargo.exe HINTS "$ENV{HOME}/.cargo/bin" "$ENV{USERPROFILE}/.cargo/bin")
    if(NOT KZPOCKET_BUN OR NOT KZPOCKET_CARGO)
        set(${out} "PocketJS SDK を作るための bun と cargo (Rust) がありません (作成済みの SDK を KZPOCKET_SDK_DIR に渡してもよい)" PARENT_SCOPE)
    endif()
endfunction()

if(NOT KRT_GUI STREQUAL "AUTO" AND NOT KRT_GUI)
    set(KRT_GUI_ENABLED OFF)
else()
    _krt_gui_problem(_krt_problem)
    if(NOT _krt_problem)
        set(KRT_GUI_ENABLED ON)
    elseif(KRT_GUI STREQUAL "AUTO")
        message(WARNING "krkrz_tools: 画面の無い CLI だけの exe を作ります。${_krt_problem}")
        set(KRT_GUI_ENABLED OFF)
    else()
        message(FATAL_ERROR "krkrz_tools: 画面を作れません (KRT_GUI=ON)。${_krt_problem}")
    endif()
endif()
message(STATUS "krkrz_tools: 画面 = ${KRT_GUI_ENABLED} (KRT_GUI=${KRT_GUI})")

if(KRT_GUI_ENABLED)
    list(APPEND VCPKG_MANIFEST_FEATURES "gui")   # vcpkg.json の gui (SDL3・FreeType・HarfBuzz)
endif()
