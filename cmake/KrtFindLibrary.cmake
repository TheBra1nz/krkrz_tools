#---------------------------------------------------------------------------
# krt_find_library(<変数の接頭辞> <ライブラリ名>)
#
# CMake の設定ファイルを提供しない vcpkg のライブラリを探し、<接頭辞>_LIBRARY を作る。
#
# vcpkg は Debug 版を debug/lib、Release 版を lib に置く。素の find_library は、構成が
# 複数あるジェネレータ (Ninja Multi-Config) では debug/lib を先に見つけるため、Release の
# exe にも Debug 版が入る。ここでは両方を探し、構成ごとに使い分ける。
#---------------------------------------------------------------------------
include(SelectLibraryConfigurations)

macro(krt_find_library _prefix _name)
    set(_krt_vcpkg "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}")
    find_library(${_prefix}_LIBRARY_RELEASE NAMES ${_name} PATHS "${_krt_vcpkg}/lib" NO_DEFAULT_PATH)
    find_library(${_prefix}_LIBRARY_DEBUG NAMES ${_name} PATHS "${_krt_vcpkg}/debug/lib" NO_DEFAULT_PATH)
    # vcpkg を使わないとき
    find_library(${_prefix}_LIBRARY_RELEASE NAMES ${_name})
    if(NOT ${_prefix}_LIBRARY_RELEASE)
        message(FATAL_ERROR "krkrz_tools: ライブラリ ${_name} が見つかりません")
    endif()
    unset(${_prefix}_LIBRARY CACHE)
    select_library_configurations(${_prefix})
endmacro()
