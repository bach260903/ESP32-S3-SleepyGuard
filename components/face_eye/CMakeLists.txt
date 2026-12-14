# Feature 004: face + eye analysis (ESP-DL). The eye CNN v2 is embedded from models/ (spike 003, D-004).
idf_component_register(SRCS "face_eye.cpp" "eye_cnn.cpp"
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
target_add_aligned_binary_data(${COMPONENT_LIB} ${CMAKE_CURRENT_SOURCE_DIR}/models/eye_state_v2.espdl BINARY)
