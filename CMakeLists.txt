cmake_minimum_required(VERSION 3.16)
set(CMAKE_TOOLCHAIN_FILE "$ENV{VITASDK}/share/vita.toolchain.cmake" CACHE PATH "VitaSDK")
project(VitaKoel VERSION 1.0.1 LANGUAGES C CXX)
include("${VITASDK}/share/vita.cmake")

# Garder le couple en-têtes / bibliothèque du paquet officiel curl-mbedtls.
set(CURL_PACKAGE "${CMAKE_CURRENT_SOURCE_DIR}/build/curl-mbedtls-8.24.0-1-vita.pkg.tar.xz")
file(SHA256 "${CURL_PACKAGE}" CURL_DIGEST)
if(NOT CURL_DIGEST STREQUAL "4498a326b311b6585977c778e115aff0f3b3d8a26409533ab9bb64a1afbdfcee")
  message(FATAL_ERROR "Le paquet curl-mbedtls ne correspond pas à la version attendue.")
endif()
set(CURL_ROOT "${CMAKE_CURRENT_BINARY_DIR}/curl-vita")
file(MAKE_DIRECTORY "${CURL_ROOT}")
execute_process(COMMAND "${CMAKE_COMMAND}" -E tar xf "${CURL_PACKAGE}"
                WORKING_DIRECTORY "${CURL_ROOT}" RESULT_VARIABLE extracted)
if(NOT extracted EQUAL 0)
  message(FATAL_ERROR "Extraction de curl-mbedtls impossible.")
endif()
add_executable(VitaKoel src/main.cpp src/keyboard.cpp src/screen.cpp src/koel.cpp src/tls.cpp src/player.cpp
                         src/vault.cpp src/input.cpp src/cover.cpp src/language.cpp)
include(tools/avif.cmake)
target_compile_definitions(VitaKoel PRIVATE VK_VERSION="${PROJECT_VERSION}")
target_include_directories(VitaKoel BEFORE PRIVATE "${CURL_ROOT}/arm-vita-eabi/include")
target_compile_features(VitaKoel PRIVATE cxx_std_17)
target_compile_options(VitaKoel PRIVATE -Wall -Wextra -O2)
# Réserver au convertisseur VitaSDK de la place après le segment de code.
set(VITA_LAYOUT "${CMAKE_CURRENT_SOURCE_DIR}/tools/vita-layout.ld")
target_link_options(VitaKoel PRIVATE "-Wl,-T,${VITA_LAYOUT}")
set_property(TARGET VitaKoel APPEND PROPERTY LINK_DEPENDS "${VITA_LAYOUT}")
target_link_libraries(VitaKoel PRIVATE
  vita2d freetype png turbojpeg jpeg webpdecoder bz2
  "${CURL_ROOT}/arm-vita-eabi/lib/libcurl.a" mbedtls mbedx509 mbedcrypto zstd jsoncpp
  avformat avcodec swresample avutil mp3lame mpg123
  z m pthread
  SceAppMgr_stub SceCommonDialog_stub SceDisplay_stub SceGxm_stub ScePgf_stub
  SceSysmodule_stub SceCtrl_stub SceAudio_stub SceAppUtil_stub SceIme_stub SceTouch_stub
  SceNet_stub SceNetCtl_stub SceIofilemgr_stub ScePower_stub
)

# Seuls les fichiers listés ici entrent dans le VPK. La clé reste sur la console.
set(CA_FILE "/etc/ssl/certs/ca-certificates.crt" CACHE FILEPATH "Racines de confiance TLS")
if(NOT EXISTS "${CA_FILE}")
  message(FATAL_ERROR "Indique le chemin du fichier des autorités avec -DCA_FILE=...")
endif()
find_program(PYTHON python3 REQUIRED)
set(CA_HEADER "${CMAKE_CURRENT_BINARY_DIR}/ca_bundle.hpp")
add_custom_command(OUTPUT "${CA_HEADER}"
  COMMAND "${PYTHON}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/embed_ca.py" "${CA_FILE}" "${CA_HEADER}"
  DEPENDS "${CA_FILE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/embed_ca.py"
  VERBATIM)
target_sources(VitaKoel PRIVATE "${CA_HEADER}")
target_include_directories(VitaKoel PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS tools/livearea.py)
execute_process(COMMAND "${PYTHON}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/livearea.py" "${PROJECT_VERSION}"
                WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}" RESULT_VARIABLE status)
if(NOT status EQUAL 0)
  message(FATAL_ERROR "Échec de la création des ressources LiveArea")
endif()
# APP_VER utilise deux groupes de chiffres. La révision du paquet augmente
# aussi pour un correctif. 00.09 = v0.9, 00.10 = v0.9.1, 00.11 = v0.9.2, 00.12 = v0.9.3, 01.00 = v1.0, 01.01 = v1.0.1.
set(LIVEAREA_REV 101)
configure_file(assets/template.xml "${CMAKE_CURRENT_BINARY_DIR}/template.xml" @ONLY)
vita_create_self(VitaKoel.self VitaKoel)
math(EXPR SFO_MAJOR "${LIVEAREA_REV} / 100")
math(EXPR SFO_MINOR "${LIVEAREA_REV} % 100")
foreach(part MAJOR MINOR)
  if(SFO_${part} LESS 10)
    set(SFO_${part} "0${SFO_${part}}")
  endif()
endforeach()
vita_create_vpk(VitaKoel.vpk VKEL00001 VitaKoel.self
  VERSION "${SFO_MAJOR}.${SFO_MINOR}" NAME "VitaKoel"
  FILE assets/Lato-Regular.ttf Lato-Regular.ttf
  FILE assets/Lato-Bold.ttf Lato-Bold.ttf
  FILE assets/OFL.txt OFL.txt
  FILE LICENSE LICENSE
  FILE "${avif_src}/LICENSE" licenses/libavif.txt
  FILE "${aom_src}/LICENSE" licenses/libaom.txt
  FILE "${aom_src}/PATENTS" licenses/libaom-patents.txt
  FILE "${CMAKE_CURRENT_BINARY_DIR}/banner.png" banner.png
  FILE "${CMAKE_CURRENT_BINARY_DIR}/album-bg.png" album-bg.png
  FILE "${CMAKE_CURRENT_BINARY_DIR}/logo.png" logo.png
  FILE "${CMAKE_CURRENT_BINARY_DIR}/icon0.png" sce_sys/icon0.png
  FILE "${CMAKE_CURRENT_BINARY_DIR}/bg.png" sce_sys/livearea/contents/bg.png
  FILE "${CMAKE_CURRENT_BINARY_DIR}/startup.png" sce_sys/livearea/contents/startup.png
  FILE "${CMAKE_CURRENT_BINARY_DIR}/template.xml" sce_sys/livearea/contents/template.xml
)
