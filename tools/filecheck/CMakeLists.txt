krt_add_tool(krkrcheck
    SOURCES main.cpp FileCheck.cpp CheckScreen.cpp
    LIBS    krt_sig
)
target_compile_definitions(krkrcheck PRIVATE KRT_VERSION="${PROJECT_VERSION}")
