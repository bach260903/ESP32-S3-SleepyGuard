# Feature 010: trips in numbers, kept in the flash of the board (pure C, no ESP-IDF dependency; host tested).
idf_component_register(SRCS "trip_log.c" INCLUDE_DIRS "include")
