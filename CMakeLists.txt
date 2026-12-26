cmake_minimum_required(VERSION 3.22)
project(lps22hh C)

# Driver only. Tests and checks run from the Makefile.
add_library(lps22hh STATIC src/lps22hh.c)
target_include_directories(lps22hh PUBLIC include)
target_compile_features(lps22hh PUBLIC c_std_11)
