if(NOT DEFINED QT_DEPLOY_TARGET_FILE OR QT_DEPLOY_TARGET_FILE STREQUAL "")
    message(FATAL_ERROR "QT_DEPLOY_TARGET_FILE is required")
endif()

if(NOT DEFINED QT_DEPLOY_OUTPUT_DIR OR QT_DEPLOY_OUTPUT_DIR STREQUAL "")
    message(FATAL_ERROR "QT_DEPLOY_OUTPUT_DIR is required")
endif()

if(NOT DEFINED QT_DEPLOY_WINDEPLOYQT OR QT_DEPLOY_WINDEPLOYQT STREQUAL "")
    message(FATAL_ERROR "QT_DEPLOY_WINDEPLOYQT is required")
endif()

if(NOT EXISTS "${QT_DEPLOY_WINDEPLOYQT}")
    message(FATAL_ERROR "windeployqt not found at '${QT_DEPLOY_WINDEPLOYQT}'")
endif()

file(MAKE_DIRECTORY "${QT_DEPLOY_OUTPUT_DIR}")

execute_process(
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${QT_DEPLOY_TARGET_FILE}"
        "${QT_DEPLOY_OUTPUT_DIR}/open-midgard.exe"
    RESULT_VARIABLE _copy_result
)
if(NOT _copy_result EQUAL 0)
    message(FATAL_ERROR "Failed to copy target executable into '${QT_DEPLOY_OUTPUT_DIR}'")
endif()

# Only enumerate files from this windeployqt run. OldRO and incremental
# build directories can contain unrelated or obsolete libraries.
string(RANDOM LENGTH 16 ALPHABET 0123456789abcdef _suffix)
set(_stage "${CMAKE_CURRENT_BINARY_DIR}/qt-stage-${_suffix}")
file(MAKE_DIRECTORY "${_stage}")
execute_process(
    COMMAND "${QT_DEPLOY_WINDEPLOYQT}"
        --release
        --dir "${_stage}"
        --qmldir "${QT_DEPLOY_QML_DIR}"
        "${QT_DEPLOY_TARGET_FILE}"
    COMMAND_ERROR_IS_FATAL ANY
)

set(_runtime "${QT_DEPLOY_OUTPUT_DIR}/thirdparty")
file(MAKE_DIRECTORY "${_runtime}/qt")
file(GLOB _dlls LIST_DIRECTORIES false RELATIVE "${_stage}" "${_stage}/*.dll")
foreach(_required Qt6Core.dll Qt6Gui.dll Qt6Qml.dll Qt6Quick.dll)
    if(NOT EXISTS "${_stage}/${_required}")
        message(FATAL_ERROR "windeployqt did not stage ${_required}")
    endif()
endforeach()

set(_manifest "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n")
string(APPEND _manifest "<assembly xmlns=\"urn:schemas-microsoft-com:asm.v1\" manifestVersion=\"1.0\">\n"
    "  <assemblyIdentity type=\"win32\" name=\"thirdparty\" version=\"1.0.0.0\" processorArchitecture=\"${QT_DEPLOY_ARCH}\"/>\n")
foreach(_dll IN LISTS _dlls)
    configure_file("${_stage}/${_dll}" "${_runtime}/${_dll}" COPYONLY)
    string(APPEND _manifest "  <file name=\"${_dll}\"/>\n")
endforeach()
file(WRITE "${_runtime}/thirdparty.manifest" "${_manifest}</assembly>\n")

file(GLOB _entries "${_stage}/*")
foreach(_entry IN LISTS _entries)
    if(IS_DIRECTORY "${_entry}")
        file(COPY "${_entry}" DESTINATION "${_runtime}/qt")
    endif()
endforeach()
file(REMOVE_RECURSE "${_stage}")

file(WRITE "${QT_DEPLOY_OUTPUT_DIR}/qt.conf" [=[
[Paths]
Prefix = thirdparty/qt
Plugins = .
Imports = qml
Qml2Imports = qml
Translations = translations
]=])

if(DEFINED QT_DEPLOY_LICENSES_DIR AND EXISTS "${QT_DEPLOY_LICENSES_DIR}")
    execute_process(
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${QT_DEPLOY_OUTPUT_DIR}/licenses"
        RESULT_VARIABLE _mkdir_result
    )
    if(NOT _mkdir_result EQUAL 0)
        message(FATAL_ERROR "Failed to create licenses directory in '${QT_DEPLOY_OUTPUT_DIR}'")
    endif()

    execute_process(
        COMMAND "${CMAKE_COMMAND}" -E copy_directory
            "${QT_DEPLOY_LICENSES_DIR}"
            "${QT_DEPLOY_OUTPUT_DIR}/licenses/qt"
        RESULT_VARIABLE _license_copy_result
    )
    if(NOT _license_copy_result EQUAL 0)
        message(FATAL_ERROR "Failed to copy Qt license notices into '${QT_DEPLOY_OUTPUT_DIR}'")
    endif()
endif()
