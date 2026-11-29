# NewGRFs bundled for Archipelago seeds (FIRS); see tools/update-firs.py in the Archipelago repository.
set(BUNDLED_NEWGRF_SOURCE_FILES
        ${CMAKE_CURRENT_SOURCE_DIR}/firs.grf
        ${CMAKE_CURRENT_SOURCE_DIR}/firs-license.txt
        ${CMAKE_CURRENT_SOURCE_DIR}/firs-readme.txt
)

foreach(NEWGRF_SOURCE_FILE IN LISTS BUNDLED_NEWGRF_SOURCE_FILES)
    get_filename_component(NEWGRF_SOURCE_FILE_NAME "${NEWGRF_SOURCE_FILE}" NAME)
    set(NEWGRF_BINARY_FILE "${CMAKE_BINARY_DIR}/newgrf/${NEWGRF_SOURCE_FILE_NAME}")
    add_custom_command_timestamp(OUTPUT ${NEWGRF_BINARY_FILE}
            COMMAND ${CMAKE_COMMAND} -E copy ${NEWGRF_SOURCE_FILE} ${NEWGRF_BINARY_FILE}
            MAIN_DEPENDENCY ${NEWGRF_SOURCE_FILE}
            COMMENT "Copying ${NEWGRF_SOURCE_FILE_NAME} bundled NewGRF"
    )
    list(APPEND BUNDLED_NEWGRF_BINARY_FILES ${NEWGRF_BINARY_FILE})
endforeach()

add_custom_target_timestamp(bundled_newgrf_files
        DEPENDS
        ${BUNDLED_NEWGRF_BINARY_FILES}
)
add_dependencies(basesets bundled_newgrf_files)
