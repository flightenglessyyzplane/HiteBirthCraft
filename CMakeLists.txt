cmake_minimum_required(VERSION 3.24)
project(HiteBirthCraft VERSION 1.3.0 LANGUAGES C CXX RC)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_STANDARD 11)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT WIN32)
    message(FATAL_ERROR "Hite Birth Craft Launcher targets Windows (Win32 + WebView2).")
endif()

file(GLOB HBC_CORE_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/core/*.cpp"
)

add_library(hbc_core STATIC
    ${HBC_CORE_SOURCES}
    third_party/miniz/miniz.c
    third_party/miniz/miniz_tdef.c
    third_party/miniz/miniz_tinfl.c
    third_party/miniz/miniz_zip.c
)
target_include_directories(hbc_core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/miniz"
)
target_compile_definitions(hbc_core PUBLIC
    UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN
)
file(TO_CMAKE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/resources" HBC_RESOURCE_PATH)
target_compile_definitions(hbc_core PRIVATE HBC_SOURCE_RESOURCE_DIR="${HBC_RESOURCE_PATH}")
set(HBC_PUBLIC_MS_CLIENT_ID "" CACHE STRING "Publisher's registered Microsoft desktop application ID")
if(HBC_PUBLIC_MS_CLIENT_ID)
    string(LENGTH "${HBC_PUBLIC_MS_CLIENT_ID}" ms_id_length)
    if(NOT ms_id_length EQUAL 36 OR NOT HBC_PUBLIC_MS_CLIENT_ID MATCHES "^[0-9a-fA-F-]+$")
        message(FATAL_ERROR "HBC_PUBLIC_MS_CLIENT_ID must be a public application GUID")
    endif()
    target_compile_definitions(hbc_core PRIVATE HBC_PUBLIC_MS_CLIENT_ID="${HBC_PUBLIC_MS_CLIENT_ID}")
endif()
target_compile_options(hbc_core PRIVATE
    -Wall -Wextra
    -Wno-unused-parameter -Wno-unused-function -Wno-unused-variable
    -Wno-dangling-else -Wno-unknown-pragmas -Wno-cast-function-type
)
target_link_libraries(hbc_core PUBLIC
    winhttp bcrypt crypt32 ws2_32 iphlpapi ole32 oleaut32 uuid shlwapi advapi32 shell32
)

add_executable(HiteBirthCraft WIN32
    src/main.cpp
    src/app.cpp
    src/app_api.cpp
    src/platform/smtc.cpp
)
target_include_directories(HiteBirthCraft PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/webview2"
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/platform"
)
target_link_libraries(HiteBirthCraft PRIVATE
    hbc_core runtimeobject dwmapi comdlg32 shell32 gdi32 user32 advapi32 ole32 oleaut32 uuid
)
target_link_options(HiteBirthCraft PRIVATE
    -municode -static-libgcc -static-libstdc++ -static
)

file(GLOB_RECURSE HBC_WEB_ASSET_FILES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/web/*"
)
set(HBC_EMBEDDED_RC "${CMAKE_CURRENT_SOURCE_DIR}/resources/embedded/embedded_assets.rc")
set(HBC_EMBEDDED_MANIFEST "${CMAKE_CURRENT_SOURCE_DIR}/resources/embedded/embedded_manifest.json")
set(HBC_EMBEDDED_OBJ "${CMAKE_BINARY_DIR}/embedded_assets.obj")
add_custom_command(
    OUTPUT "${HBC_EMBEDDED_OBJ}"
    COMMAND "${CMAKE_COMMAND}" -E chdir "${CMAKE_CURRENT_SOURCE_DIR}"
            "${CMAKE_RC_COMPILER}" -I "${CMAKE_CURRENT_SOURCE_DIR}"
            -i "${HBC_EMBEDDED_RC}" -O coff -o "${HBC_EMBEDDED_OBJ}"
    DEPENDS "${HBC_EMBEDDED_RC}" "${HBC_EMBEDDED_MANIFEST}"
            "${CMAKE_CURRENT_SOURCE_DIR}/resources/app.ico"
            "${CMAKE_CURRENT_SOURCE_DIR}/third_party/webview2/WebView2Loader.dll"
            "${CMAKE_CURRENT_SOURCE_DIR}/resources/seed/version_manifest_v2.json"
            ${HBC_WEB_ASSET_FILES}
    COMMENT "Embedding web UI, WebView2Loader.dll, seed manifest and application icon"
    VERBATIM
)
add_custom_target(hbc_embedded_assets DEPENDS "${HBC_EMBEDDED_OBJ}")
add_dependencies(HiteBirthCraft hbc_embedded_assets)
target_link_libraries(HiteBirthCraft PRIVATE "${HBC_EMBEDDED_OBJ}")

add_custom_command(TARGET HiteBirthCraft POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/webview2/WebView2Loader.dll"
        "$<TARGET_FILE_DIR:HiteBirthCraft>/WebView2Loader.dll"
    COMMAND ${CMAKE_COMMAND} -E remove_directory "$<TARGET_FILE_DIR:HiteBirthCraft>/web"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/web"
        "$<TARGET_FILE_DIR:HiteBirthCraft>/web"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/resources"
        "$<TARGET_FILE_DIR:HiteBirthCraft>/resources"
    COMMENT "Staging WebView2Loader, web UI and seed resources next to the launcher"
    VERBATIM
)

add_executable(hbc_selftest tests/selftest.cpp)
target_include_directories(hbc_selftest PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party"
)
target_link_libraries(hbc_selftest PRIVATE hbc_core)
target_link_options(hbc_selftest PRIVATE -static-libgcc -static-libstdc++ -static)

enable_testing()
add_test(NAME hbc_core_selftest COMMAND hbc_selftest)
