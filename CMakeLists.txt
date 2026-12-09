cmake_minimum_required(VERSION 3.22)
project(s3g_fizr LANGUAGES CXX)

add_library(fizr SHARED native/fizr_android.cpp)
target_compile_features(fizr PRIVATE cxx_std_17)
target_compile_options(fizr PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(fizr PRIVATE aaudio)
