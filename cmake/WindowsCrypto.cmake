# Optional, project-local dependency for the Windows UCRT64 build.
cmake_minimum_required(VERSION 3.24)
get_filename_component(root "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
set(pkg "${root}/build/ucrt64-4.1.1.pkg.tar.zst")
set(dest "${root}/build/crypto-4.1.1-2")
set(digest 13573870b96706a91d1670f641aaf9828d471105a272f14ef01eba9c9d66dfaf)
if(NOT EXISTS "${pkg}")
  file(MAKE_DIRECTORY "${root}/build")
  file(DOWNLOAD
    "https://repo.msys2.org/mingw/ucrt64/mingw-w64-ucrt-x86_64-openssl-4.1.1-2-any.pkg.tar.zst"
    "${pkg}" EXPECTED_HASH "SHA256=${digest}" TLS_VERIFY ON TIMEOUT 90)
endif()
file(SHA256 "${pkg}" actual)
if(NOT actual STREQUAL digest)
  message(FATAL_ERROR "Unexpected OpenSSL archive digest")
endif()
if(NOT EXISTS "${dest}")
  file(ARCHIVE_EXTRACT INPUT "${pkg}" DESTINATION "${dest}"
    PATTERNS "ucrt64/include/openssl/*" "ucrt64/lib/libcrypto.a"
             "ucrt64/share/licenses/openssl/LICENSE")
endif()
if(NOT EXISTS "${dest}/ucrt64/include/openssl/evp.h" OR NOT EXISTS "${dest}/ucrt64/lib/libcrypto.a")
  message(FATAL_ERROR "Incomplete OpenSSL extraction")
endif()
message(STATUS "Use -DOPENSSL_ROOT_DIR=${dest}/ucrt64")
