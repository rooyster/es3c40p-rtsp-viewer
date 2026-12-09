set(oh "${CMAKE_CURRENT_LIST_DIR}/../../third_party/openh264/codec")
file(GLOB oh_srcs "${oh}/common/src/*.cpp" "${oh}/decoder/core/src/*.cpp" "${oh}/decoder/plus/src/*.cpp")
idf_component_register(SRCS "h264dec.cpp" "port/oh_int32_fix.cpp" ${oh_srcs}
                       INCLUDE_DIRS "include"
                       PRIV_INCLUDE_DIRS "port" "${oh}/api/wels" "${oh}/common/inc" "${oh}/decoder/core/inc" "${oh}/decoder/plus/inc"
                       REQUIRES pthread)
set_source_files_properties(${oh_srcs} PROPERTIES COMPILE_OPTIONS "-w;-O3")
set_source_files_properties("${oh}/common/src/WelsThreadLib.cpp" PROPERTIES COMPILE_OPTIONS
                            "-w;-O3;-include;${CMAKE_CURRENT_LIST_DIR}/port/esp_pthread_compat.h")
