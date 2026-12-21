cmake_minimum_required(VERSION 3.16)
project(vibra_package_consumer LANGUAGES CXX)

find_package(vibra_portable 0.1 CONFIG REQUIRED)

add_executable(vibra_package_consumer main.cpp)
target_link_libraries(vibra_package_consumer PRIVATE vibra::portable)
