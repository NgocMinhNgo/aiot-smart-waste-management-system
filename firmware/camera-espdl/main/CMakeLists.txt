# The model is linked into the firmware image. 224 first; 160 if it is too slow or too big:
#   PlatformIO: pio run -e s3-160        ESP-IDF: idf.py -DSB_MODEL_INPUT=160 build
if(NOT DEFINED SB_MODEL_INPUT)
    set(SB_MODEL_INPUT 224)
endif()
if(NOT SB_MODEL_INPUT STREQUAL "224" AND NOT SB_MODEL_INPUT STREQUAL "160")
    message(FATAL_ERROR "SB_MODEL_INPUT must be 224 or 160")
endif()
option(SB_TRAY_ROI "Use the fixed tray crop and V12.1.5 weights" OFF)
if(SB_TRAY_ROI)
    if(NOT SB_MODEL_INPUT STREQUAL "224")
        message(FATAL_ERROR "The tray model requires 224")
    endif()
    set(model "${CMAKE_CURRENT_LIST_DIR}/../../../smartbin-ai/models/tray-12.1.5-roi/model.espdl")
else()
    set(model "${CMAKE_CURRENT_LIST_DIR}/../../../smartbin-ai/models/mobilenet-v2-${SB_MODEL_INPUT}.espdl")
endif()

idf_component_register(
    SRCS "main.cpp" "classifier.cpp"
    INCLUDE_DIRS "."
    REQUIRES smartbin_core esp_driver_uart esp_timer
    EMBED_FILES "${model}")

target_compile_definitions(${COMPONENT_LIB} PRIVATE SB_MODEL_INPUT=${SB_MODEL_INPUT})
if(SB_TRAY_ROI)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE SB_TRAY_ROI=1)
endif()
