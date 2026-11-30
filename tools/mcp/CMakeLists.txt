cmake_minimum_required(VERSION 3.30)

find_package(Boost 1.92 REQUIRED COMPONENTS json beast asio)
find_package(OpenSSL 3 REQUIRED)
if(NOT TARGET mcp::mcpp)
    if(ZXKIT_USE_SYSTEM_DEPS)
        find_package(MCPpp 0.1 REQUIRED CONFIG COMPONENTS core)
    else()
        include(FetchContent)
        FetchContent_Declare(MCPpp
            GIT_REPOSITORY https://github.com/bog-dan-ro/MCPpp.git
            GIT_TAG 164a284ed5d77c9c4144791aa52e6c174c98ecb8)
        FetchContent_MakeAvailable(MCPpp)
    endif()
endif()

add_executable(zx-mcp
    main.cpp
    Tools.cpp
    Support.cpp
    Roms.cpp
    BasicListing.cpp
    Download.cpp
    Next.cpp
    Inputs.cpp
    MountedMedia.cpp
    Rzx.cpp
    Screen.cpp
)
target_link_libraries(zx-mcp PRIVATE ZX::Kit mcp::mcpp Boost::json Boost::beast Boost::asio OpenSSL::SSL OpenSSL::Crypto)
target_compile_features(zx-mcp PRIVATE cxx_std_26)

if(ZXKIT_INSTALL)
    install(TARGETS zx-mcp RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    install(FILES README.md DESTINATION ${CMAKE_INSTALL_DATADIR}/zxkit/zx-mcp)
    install(DIRECTORY skills/zx-mcp DESTINATION ${CMAKE_INSTALL_DATADIR}/zxkit/zx-mcp/skills
        PATTERN "__pycache__" EXCLUDE PATTERN "*.pyc" EXCLUDE)
    install(FILES ${PROJECT_SOURCE_DIR}/tests/fixtures/roms/README.copyright
        DESTINATION ${CMAKE_INSTALL_DATADIR}/zxkit/zx-mcp RENAME ROM-NOTICES)
endif()
