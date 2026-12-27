add_library(nvme_driver)

target_include_directories(nvme_driver PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}) # make src/ a default include directory

target_link_libraries(nvme_driver PUBLIC PkgConfig::libvfn)

add_subdirectory(data_structures)
add_subdirectory(driver)
add_subdirectory(memory_allocators)
add_subdirectory(runtime)
add_subdirectory(utils)