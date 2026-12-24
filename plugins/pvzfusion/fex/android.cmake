target_include_directories(JemallocLibs PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/FEXCore/include")
set(CMAKE_CXX_STANDARD 20)
add_library(pvzfusion SHARED
    "${OCHA_FEX}/../src/plugin.cpp"
    "${OCHA_FEX}/runtime.cpp"
    Source/Tools/CommonTools/DummyHandlers.cpp)
target_include_directories(pvzfusion PRIVATE "${CMAKE_BINARY_DIR}" Source/Tools
    "${OCHA_FEX}/../../shared" "${OCHA_FEX}/../../../sdk/include")
target_compile_options(pvzfusion PRIVATE -fno-exceptions -fno-rtti -fno-strict-aliasing
    -fvisibility=hidden -fvisibility-inlines-hidden)
target_link_libraries(pvzfusion FEXCore FEXCore_Base JemallocLibs android log)
target_link_options(pvzfusion PRIVATE -Wl,-Bsymbolic-functions,--exclude-libs,ALL,--gc-sections,--no-undefined,-z,max-page-size=16384,-z,relro,-z,now)
if(ENABLE_LTO)
    set(CMAKE_CXX_LINK_OPTIONS_IPO "-flto=thin" "-fuse-ld=lld")
    set(CMAKE_C_LINK_OPTIONS_IPO "-flto=thin" "-fuse-ld=lld")
endif()
set_target_properties(pvzfusion PROPERTIES OUTPUT_NAME pvzfusion PREFIX "")
add_dependencies(pvzfusion IR_INC CONFIG_INC)
# Private integration test. It is not part of the plugin or the Android APK.
if(EXISTS "${OCHA_FEX}/../../../tests/pvzfusion_init.cpp")
    add_executable(pvzfusion_init EXCLUDE_FROM_ALL
        "${OCHA_FEX}/../../../tests/pvzfusion_init.cpp"
        Source/Tools/CommonTools/DummyHandlers.cpp)
    target_include_directories(pvzfusion_init PRIVATE "${CMAKE_BINARY_DIR}" "${OCHA_FEX}" Source/Tools)
    target_compile_options(pvzfusion_init PRIVATE -fno-exceptions -fno-rtti -fno-strict-aliasing)
    target_link_libraries(pvzfusion_init FEXCore FEXCore_Base JemallocLibs android log)
    add_dependencies(pvzfusion_init IR_INC CONFIG_INC)
endif()
