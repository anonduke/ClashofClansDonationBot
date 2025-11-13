cmake_minimum_required(VERSION 3.15)
project(DonationBot)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Set OpenCV directory (modify this path to your OpenCV installation)
set(OpenCV_DIR "C:/opencv/build" CACHE PATH "OpenCV directory")
list(APPEND CMAKE_PREFIX_PATH "C:/opencv/build")

# Find OpenCV
find_package(OpenCV REQUIRED HINTS "C:/opencv/build")

# Include nlohmann/json (header-only library)
# Download from: https://github.com/nlohmann/json/releases
include_directories(${CMAKE_SOURCE_DIR}/include)

# Add executable
add_executable(donation_core donation_core.cpp)

# Link OpenCV libraries
target_link_libraries(donation_core ${OpenCV_LIBS})

# Link Windows libraries
target_link_libraries(donation_core gdi32 user32)

# Include OpenCV headers
target_include_directories(donation_core PRIVATE ${OpenCV_INCLUDE_DIRS})

# Optimize for Release
if(CMAKE_BUILD_TYPE MATCHES Release)
    target_compile_options(donation_core PRIVATE /O2)
endif()