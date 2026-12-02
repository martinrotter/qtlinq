# For license of this file, see <project-root-folder>/LICENSE.
cmake_minimum_required(VERSION 3.16)

if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
  project(QtLinqComparison LANGUAGES CXX)
endif()

find_package(QT NAMES Qt6 Qt5 REQUIRED COMPONENTS Core)
find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Core)

set(QTLINQ_BENCH_UPSTREAM "" CACHE PATH "Directory containing the three pinned LINQ source checkouts")
if(NOT EXISTS "${QTLINQ_BENCH_UPSTREAM}/cdervis-linq/include/linq.hpp"
   OR NOT EXISTS "${QTLINQ_BENCH_UPSTREAM}/qb-linq/single_header/linq.h"
   OR NOT EXISTS "${QTLINQ_BENCH_UPSTREAM}/boolinq/include/boolinq/boolinq.h")
  message(FATAL_ERROR "Set QTLINQ_BENCH_UPSTREAM to the directory containing cdervis-linq, qb-linq and boolinq.")
endif()

add_executable(qtlinq_comparison comparison.cpp)
set_target_properties(qtlinq_comparison PROPERTIES
  AUTOMOC OFF
  CXX_STANDARD 17
  CXX_STANDARD_REQUIRED YES
  CXX_EXTENSIONS NO
)
target_link_libraries(qtlinq_comparison PRIVATE Qt${QT_VERSION_MAJOR}::Core)
target_include_directories(qtlinq_comparison SYSTEM PRIVATE
  "${QTLINQ_BENCH_UPSTREAM}/cdervis-linq/include"
  "${QTLINQ_BENCH_UPSTREAM}/qb-linq/single_header"
  "${QTLINQ_BENCH_UPSTREAM}/boolinq/include"
)
if(MSVC)
  target_compile_options(qtlinq_comparison PRIVATE /permissive- /Zc:__cplusplus /Zc:preprocessor)
endif()
