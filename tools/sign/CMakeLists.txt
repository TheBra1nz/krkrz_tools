krt_add_tool(krkrsign
    SOURCES main.cpp SignScreen.cpp
    LIBS    krt_sig
)
target_compile_definitions(krkrsign PRIVATE KRT_VERSION="${PROJECT_VERSION}")
