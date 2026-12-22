krt_add_tool(krkrloop
    SOURCES main.cpp LoopFile.cpp LoopScreen.cpp LoopWave.cpp
    LIBS    krt_audio krt_loop
)
target_compile_definitions(krkrloop PRIVATE KRT_VERSION="${PROJECT_VERSION}")
