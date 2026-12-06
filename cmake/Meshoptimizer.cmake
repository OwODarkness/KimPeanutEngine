include(FetchContent)

set(MESHOPT_BUILD_DEMO OFF CACHE BOOL "" FORCE)
set(MESHOPT_BUILD_GLTFPACK OFF CACHE BOOL "" FORCE)
set(MESHOPT_BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(MESHOPT_INSTALL OFF CACHE BOOL "" FORCE)
FetchContent_Declare(kp_meshoptimizer
    URL https://codeload.github.com/zeux/meshoptimizer/tar.gz/a225a5772c29aef9fc8c182791dcaba048817cf9
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    URL_HASH SHA256=b8781a3253f3d66db330e220b0388d3b39b6a92038f50c0b717d4c18bdbfb0b1)
FetchContent_MakeAvailable(kp_meshoptimizer)
add_library(KP::Meshoptimizer ALIAS meshoptimizer)
