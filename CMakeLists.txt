cmake_minimum_required(VERSION 3.16)
project(WHIPReceiver VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Platform-specific settings
if(WIN32)
    set(CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS ON)
    add_definitions(-DWIN32_LEAN_AND_MEAN)
    add_definitions(-DNOMINMAX)
    add_definitions(-D_WIN32_WINNT=0x0A00)  # Windows 10
endif()

# Build options
option(BUILD_EXAMPLES "Build example applications" ON)
option(ENABLE_LOGGING "Enable detailed logging" ON)
option(STATIC_BUILD "Build static libraries" OFF)

# Find packages
find_package(Threads REQUIRED)

# Include FetchContent for downloading dependencies
include(FetchContent)

# Set common fetch content properties
set(FETCHCONTENT_QUIET OFF)

set(OPENSSL_ROOT_DIR "C:\\Program Files\\OpenSSL-Win64" CACHE PATH "Path to OpenSSL root directory")

# Fetch libdatachannel
FetchContent_Declare(
    libdatachannel
    GIT_REPOSITORY https://github.com/paullouisageneau/libdatachannel.git
    GIT_TAG v0.20.1
    GIT_PROGRESS TRUE
)

# Configure libdatachannel options
set(NO_WEBSOCKET ON CACHE BOOL "Disable WebSocket support")
set(NO_EXAMPLES ON CACHE BOOL "Disable libdatachannel examples")
set(NO_TESTS ON CACHE BOOL "Disable libdatachannel tests")
set(USE_SYSTEM_SRTP OFF CACHE BOOL "Use system SRTP")


# Make libdatachannel available
FetchContent_MakeAvailable(libdatachannel)

# Optional: Fetch FFmpeg for media decoding (commented out - requires vcpkg or manual setup)
# FetchContent_Declare(
#     ffmpeg
#     URL https://www.gyan.dev/ffmpeg/builds/ffmpeg-release-essentials.zip
#     DOWNLOAD_EXTRACT_TIMESTAMP TRUE
# )
# FetchContent_MakeAvailable(ffmpeg)

# Create main executable
add_executable(whip_receiver 
    whip-receiver.cpp
)

# Set target properties
set_target_properties(whip_receiver PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin
    OUTPUT_NAME "whip_receiver"
    DEBUG_POSTFIX "_d"
)

# Include directories
target_include_directories(whip_receiver PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
)

# Link libraries
target_link_libraries(whip_receiver 
    PRIVATE 
    datachannel
    Threads::Threads
)

# Windows-specific libraries and settings
if(WIN32)
    target_link_libraries(whip_receiver 
        PRIVATE 
        ws2_32
        winmm
        bcrypt
        crypt32
        iphlpapi
        winhttp
        ole32
        oleaut32
        uuid
    )
    
    # Set subsystem for console application
    set_target_properties(whip_receiver PROPERTIES
        LINK_FLAGS "/SUBSYSTEM:CONSOLE"
    )
endif()

# Compiler-specific options
if(MSVC)
    target_compile_options(whip_receiver PRIVATE 
        /W4                 # High warning level
        /WX-                # Don't treat warnings as errors
        /permissive-        # Strict conformance
        /Zc:__cplusplus     # Correct __cplusplus macro
        /MP                 # Multi-processor compilation
    )
    
    # Disable specific warnings that external libraries might trigger
    target_compile_options(whip_receiver PRIVATE 
        /wd4251  # DLL interface warnings
        /wd4275  # DLL base class warnings
        /wd4996  # Deprecated function warnings
    )
    
    # Runtime library selection
    if(STATIC_BUILD)
        set_property(TARGET whip_receiver PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    else()
        set_property(TARGET whip_receiver PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
    endif()
    
else()
    # GCC/Clang options
    target_compile_options(whip_receiver PRIVATE 
        -Wall 
        -Wextra 
        -Wpedantic
        -Wno-unused-parameter
    )
endif()

# Configuration-specific settings
target_compile_definitions(whip_receiver PRIVATE
    $<$<CONFIG:Debug>:DEBUG>
    $<$<CONFIG:Debug>:_DEBUG>
    $<$<CONFIG:Release>:NDEBUG>
)

if(ENABLE_LOGGING)
    target_compile_definitions(whip_receiver PRIVATE ENABLE_LOGGING)
endif()

# Debug/Release specific options
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    if(MSVC)
        target_compile_options(whip_receiver PRIVATE /Od /Zi /RTC1)
        target_link_options(whip_receiver PRIVATE /DEBUG)
    else()
        target_compile_options(whip_receiver PRIVATE -g -O0 -fsanitize=address)
        target_link_options(whip_receiver PRIVATE -fsanitize=address)
    endif()
else()
    if(MSVC)
        target_compile_options(whip_receiver PRIVATE /O2 /Ob2 /DNDEBUG)
        target_link_options(whip_receiver PRIVATE /OPT:REF /OPT:ICF)
    else()
        target_compile_options(whip_receiver PRIVATE -O3 -DNDEBUG)
    endif()
endif()

# Custom post-build steps for Windows
if(WIN32)
    # Copy required DLLs to output directory
    add_custom_command(TARGET whip_receiver POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E echo "Copying runtime dependencies..."
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:datachannel>
            $<TARGET_FILE_DIR:whip_receiver>
        COMMENT "Copying libdatachannel DLL"
    )
    
    # Create a batch file for easy running
    add_custom_command(TARGET whip_receiver POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E echo_append 
            "@echo off\necho Starting WHIP Receiver...\n\"$<TARGET_FILE:whip_receiver>\" %*\npause"
            > "$<TARGET_FILE_DIR:whip_receiver>/run_receiver.bat"
        COMMENT "Creating run script"
    )
endif()

# Install rules
install(TARGETS whip_receiver 
    RUNTIME DESTINATION bin
    LIBRARY DESTINATION lib
    ARCHIVE DESTINATION lib
)

# Install runtime dependencies on Windows
if(WIN32)
    install(FILES $<TARGET_FILE:datachannel>
        DESTINATION bin
        OPTIONAL
    )
endif()

# CPack configuration for creating installers
include(CPack)
set(CPACK_PACKAGE_NAME "WHIP-Receiver")
set(CPACK_PACKAGE_VERSION ${PROJECT_VERSION})
set(CPACK_PACKAGE_DESCRIPTION "WebRTC-HTTP Ingestion Protocol Receiver")
set(CPACK_PACKAGE_CONTACT "your-email@domain.com")

if(WIN32)
    set(CPACK_GENERATOR "NSIS;ZIP")
    set(CPACK_NSIS_DISPLAY_NAME "WHIP Receiver")
    set(CPACK_NSIS_PACKAGE_NAME "WHIP Receiver")
    set(CPACK_NSIS_CONTACT "your-email@domain.com")
    set(CPACK_NSIS_MODIFY_PATH ON)
endif()

# Print configuration summary
message(STATUS "")
message(STATUS "=== WHIP Receiver Configuration ===")
message(STATUS "Build type: ${CMAKE_BUILD_TYPE}")
message(STATUS "C++ standard: ${CMAKE_CXX_STANDARD}")
message(STATUS "Static build: ${STATIC_BUILD}")
message(STATUS "Enable logging: ${ENABLE_LOGGING}")
message(STATUS "Target platform: ${CMAKE_SYSTEM_NAME}")
if(WIN32)
    message(STATUS "MSVC runtime: $<TARGET_PROPERTY:whip_receiver,MSVC_RUNTIME_LIBRARY>")
endif()
message(STATUS "Install prefix: ${CMAKE_INSTALL_PREFIX}")
message(STATUS "================================")
message(STATUS "")
