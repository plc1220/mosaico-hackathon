# Build the same fallback app catalog into the simulator and firmware.
function(windowsill_add_catalog target)
    find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)
    set(tools_dir "${CMAKE_CURRENT_FUNCTION_LIST_DIR}")
    set(package_dir "${tools_dir}/../catalog/packages")
    file(GLOB packages CONFIGURE_DEPENDS "${package_dir}/*.json")
    set(generated_dir "${CMAKE_CURRENT_BINARY_DIR}/catalog")
    set(default_catalog "${generated_dir}/catalog_default.h")
    add_custom_command(OUTPUT "${default_catalog}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${generated_dir}"
        COMMAND "${Python3_EXECUTABLE}" "${tools_dir}/catalog.py" --catalog "${package_dir}" generate "${default_catalog}"
        DEPENDS "${tools_dir}/catalog.py" ${packages}
        VERBATIM)
    target_sources(${target} PRIVATE "${default_catalog}")
    target_include_directories(${target} PRIVATE "${generated_dir}")
endfunction()
