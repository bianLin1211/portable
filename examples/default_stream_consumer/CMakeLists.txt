cmake_minimum_required(VERSION 3.16)
project(vibra_default_stream_example LANGUAGES CXX)

find_package(vibra_portable 0.1 CONFIG REQUIRED)

add_executable(vibra_default_stream_example main.cpp)
target_link_libraries(vibra_default_stream_example PRIVATE vibra::portable)
target_compile_features(vibra_default_stream_example PRIVATE cxx_std_17)
if(MSVC)
    target_compile_options(vibra_default_stream_example PRIVATE /W4 /permissive- /EHsc)
endif()
