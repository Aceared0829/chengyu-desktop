# Keep the standalone terminal build entry point for callers that still use it.
cmake_minimum_required(VERSION 3.16)
project(chengyu-terminal LANGUAGES CXX)

add_subdirectory(../common/appearance appearance)
