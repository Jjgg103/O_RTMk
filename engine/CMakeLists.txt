cmake_minimum_required(VERSION 3.20)
project(O_RTMk VERSION 0.1.0 DESCRIPTION "Motor físico del refractómetro de ángulo crítico O_RTMk" LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Tipo de compilación" FORCE)
endif()

# --- biblioteca del motor ----------------------------------------------------------
add_library(ortmk_core STATIC
        src/Json.cpp
        src/Optics.cpp
        src/Sample.cpp
        src/Instrument.cpp
        src/Raytrace.cpp
        src/Simulator.cpp
        src/Numerics.cpp
        src/Analysis.cpp
        src/Design.cpp
        src/LaserOptics.cpp
        src/Thermal.cpp
        src/InstrumentBudget.cpp
        src/Pressure.cpp
        src/Cell.cpp
        include/ortmk/Json.hpp
        include/ortmk/Optics.hpp
        include/ortmk/Sample.hpp
        include/ortmk/Instrument.hpp
        include/ortmk/Raytrace.hpp
        include/ortmk/Simulator.hpp
        include/ortmk/Numerics.hpp
        include/ortmk/Analysis.hpp
        include/ortmk/Design.hpp
        include/ortmk/LaserOptics.hpp
        include/ortmk/Thermal.hpp
        include/ortmk/InstrumentBudget.hpp
        include/ortmk/Pressure.hpp
        include/ortmk/Cell.hpp)
target_include_directories(ortmk_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(ortmk_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

# --- ejecutable de línea de órdenes ----------------------------------------------------
add_executable(ortmk apps/ortmk_cli.cpp)
target_link_libraries(ortmk PRIVATE ortmk_core)

# --- pruebas -----------------------------------------------------------------------------
enable_testing()
add_executable(ortmk_tests tests/test_main.cpp)
target_compile_definitions(ortmk_tests PRIVATE ORTMK_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(ortmk_tests PRIVATE ortmk_core)
add_test(NAME ortmk_tests COMMAND ortmk_tests)
add_test(NAME ortmk_demo COMMAND ortmk medir --muestra sacarosa:20 --T 25)
add_test(NAME ortmk_m1_optica COMMAND ortmk optica --diseno ${CMAKE_CURRENT_SOURCE_DIR}/../modelos/M1_minimo/diseno.json --muestra sacarosa:20)
add_test(NAME ortmk_m2_detector COMMAND ortmk detector --diseno ${CMAKE_CURRENT_SOURCE_DIR}/../modelos/M2_intermedio/diseno.json --muestra sacarosa:20 --ensayos 20)
