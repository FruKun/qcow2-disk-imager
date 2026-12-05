cmake_minimum_required(VERSION 3.20)

project(qcow2-disk-imager
    VERSION 0.1.0
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(ZLIB REQUIRED)

# Общие исходники
set(COMMON_SOURCES
    src/cli/main.cpp
    src/core/qcow2_image.cpp
    src/core/qcow2_format.cpp
    src/core/compressor.cpp
    src/core/checkpoint.cpp
    src/core/refcount.cpp
)

# Выбор платформенной реализации
if(WIN32)
    set(PLATFORM_SOURCES
        src/platform/windows/console_input.cpp
	    src/platform/windows/disk_reader.cpp
    )
elseif(UNIX)
    set(PLATFORM_SOURCES
        src/platform/linux/console_input.cpp
    )
else()
    message(FATAL_ERROR "Unsupported operating system")
endif()

add_executable(qcow2-disk-imager
    ${COMMON_SOURCES}
    ${PLATFORM_SOURCES}
)

# Указываем пути к заголовочным файлам
target_include_directories(qcow2-disk-imager
    PRIVATE
        ${PROJECT_SOURCE_DIR}/include
)

target_link_libraries(qcow2-disk-imager
    PRIVATE
        ZLIB::ZLIB
)

if(MSVC)
    target_compile_options(qcow2-disk-imager PRIVATE
        /W4
        /permissive-
	/utf-8
    )
else()
    target_compile_options(qcow2-disk-imager PRIVATE
        -Wall
        -Wextra
        -Wpedantic
    )
endif()