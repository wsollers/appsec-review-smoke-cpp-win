cmake_minimum_required(VERSION 3.20)
project(appsec_review_smoke_cpp LANGUAGES C CXX)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT MSVC)
  add_compile_options(-Wall -Wextra)
endif()
find_package(Threads REQUIRED)
enable_testing()

add_library(smoke_zlib STATIC
  third_party/zlib/adler32.c
  third_party/zlib/compress.c
  third_party/zlib/crc32.c
  third_party/zlib/deflate.c
  third_party/zlib/gzclose.c
  third_party/zlib/gzlib.c
  third_party/zlib/gzread.c
  third_party/zlib/gzwrite.c
  third_party/zlib/infback.c
  third_party/zlib/inffast.c
  third_party/zlib/inflate.c
  third_party/zlib/inftrees.c
  third_party/zlib/trees.c
  third_party/zlib/uncompr.c
  third_party/zlib/zutil.c
)
target_include_directories(smoke_zlib PUBLIC third_party/zlib)
if(UNIX)
  target_compile_definitions(smoke_zlib PRIVATE HAVE_UNISTD_H=1 _LARGEFILE64_SOURCE=1)
endif()
if(NOT MSVC)
  target_compile_options(smoke_zlib PRIVATE -w)
endif()

add_library(smoke_cjson STATIC third_party/cjson/cJSON.c)
target_include_directories(smoke_cjson PUBLIC third_party/cjson)
if(NOT MSVC)
  target_compile_options(smoke_cjson PRIVATE -w)
endif()

if(UNIX)
  add_library(smoke_bz2 STATIC
    third_party/bzip2/blocksort.c
    third_party/bzip2/huffman.c
    third_party/bzip2/crctable.c
    third_party/bzip2/randtable.c
    third_party/bzip2/compress.c
    third_party/bzip2/decompress.c
    third_party/bzip2/bzlib.c
  )
  target_include_directories(smoke_bz2 PUBLIC third_party/bzip2)
  target_compile_options(smoke_bz2 PRIVATE -w)

  add_library(smoke_lz4 STATIC
    third_party/lz4/lib/lz4.c
    third_party/lz4/lib/lz4hc.c
    third_party/lz4/lib/lz4frame.c
    third_party/lz4/lib/xxhash.c
  )
  target_include_directories(smoke_lz4 PUBLIC third_party/lz4/lib)
  target_compile_options(smoke_lz4 PRIVATE -w)

  add_executable(smoke_synthetic src/synthetic.cpp)

  add_executable(smoke_server
    src/main.cpp
    src/request.cpp
    src/session.cpp
    src/util.c
    src/protocol.cpp
    src/codec.cpp
    src/store.cpp
    src/archive.cpp
    src/auth.cpp
    src/worker.cpp
  )
  target_link_libraries(smoke_server PRIVATE smoke_zlib smoke_bz2 smoke_lz4 smoke_cjson Threads::Threads)
endif()

add_library(intake STATIC
  app/src/media.cpp
  app/src/collection.cpp
  app/src/economy.cpp
  app/src/save_crash.cpp
  app/src/matchmaking.cpp
)
target_include_directories(intake PUBLIC app/src third_party/studio_compat)
target_link_libraries(intake PUBLIC smoke_zlib smoke_cjson)

add_executable(camera-api
  app/src/api.cpp
  app/src/game_services.cpp
)
target_compile_definitions(camera-api PRIVATE CPPHTTPLIB_OPENSSL_SUPPORT)
target_link_libraries(camera-api PRIVATE intake Threads::Threads)

add_executable(studio-udp-server gameserver/src/udp_server.cpp)
target_include_directories(studio-udp-server PRIVATE gameserver/src third_party/studio_compat)
target_link_libraries(studio-udp-server PRIVATE smoke_cjson Threads::Threads)

if(WIN32)
  target_compile_definitions(intake PUBLIC _CRT_SECURE_NO_WARNINGS)
  target_compile_definitions(studio-udp-server PRIVATE _CRT_SECURE_NO_WARNINGS)
  target_link_libraries(intake PUBLIC ws2_32)
  target_link_libraries(studio-udp-server PRIVATE ws2_32)
endif()

add_executable(media-policy app/src/media_test.cpp)
target_link_libraries(media-policy PRIVATE intake)
add_test(NAME media-policy COMMAND media-policy)

add_executable(economy-policy app/src/economy_test.cpp)
target_link_libraries(economy-policy PRIVATE intake)
add_test(NAME economy-policy COMMAND economy-policy)

add_executable(save-crash-policy app/src/save_crash_test.cpp)
target_link_libraries(save-crash-policy PRIVATE intake)
add_test(NAME save-crash-policy COMMAND save-crash-policy)

add_executable(matchmaking-policy app/src/matchmaking_test.cpp)
target_link_libraries(matchmaking-policy PRIVATE intake)
add_test(NAME matchmaking-policy COMMAND matchmaking-policy)

add_executable(udp-protocol gameserver/src/udp_protocol_test.cpp)
target_include_directories(udp-protocol PRIVATE gameserver/src third_party/studio_compat)
target_link_libraries(udp-protocol PRIVATE smoke_cjson)
add_test(NAME udp-protocol COMMAND udp-protocol)

