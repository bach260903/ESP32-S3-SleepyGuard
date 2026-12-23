# Feature 004: face + eye analysis (ESP-DL). The eye CNN is embedded from models/ (spike 003, D-004; v4: D-027).
idf_component_register(SRCS "face_eye.cpp" "eye_cnn.cpp" "mouth_cnn.cpp"
                       INCLUDE_DIRS "include"
                       PRIV_INCLUDE_DIRS "." "../../main"
                       PRIV_REQUIRES espressif__human_face_detect esp_timer heap log)

idf_build_get_property(component_targets __COMPONENT_TARGETS)
if("___idf_espressif__esp-dl" IN_LIST component_targets)
    idf_component_get_property(espdl_dir espressif__esp-dl COMPONENT_DIR)
else()
    idf_component_get_property(espdl_dir esp-dl COMPONENT_DIR)
endif()
set(cmake_dir ${espdl_dir}/fbs_loader/cmake) # utilities.cmake reads cmake_dir
include(${cmake_dir}/utilities.cmake)
target_add_aligned_binary_data(${COMPONENT_LIB} ${CMAKE_CURRENT_SOURCE_DIR}/models/eye_state_v4.espdl BINARY)
if(CONFIG_BRINGUP_EYE_COMPARE) # bench: the model before it on the same pictures
    target_add_aligned_binary_data(${COMPONENT_LIB} ${CMAKE_CURRENT_SOURCE_DIR}/models/eye_state_v2.espdl BINARY)
endif()
# feature 006: the yawn model is optional (spikes/006-yawn/training/train_yawn.bat writes it)
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/models/mouth_yawn.espdl AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/models/mouth_yawn_testvec.h)
    target_add_aligned_binary_data(${COMPONENT_LIB} ${CMAKE_CURRENT_SOURCE_DIR}/models/mouth_yawn.espdl BINARY)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE FACE_HAVE_YAWN_MODEL=1)
else()
    target_compile_definitions(${COMPONENT_LIB} PRIVATE FACE_HAVE_YAWN_MODEL=0)
endif()
