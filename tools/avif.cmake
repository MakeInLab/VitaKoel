# Les deux bibliothèques utilisent leur propre projet CMake pour ne pas
# modifier les options de compilation de VitaKoel ni le SDK installé.
include(ExternalProject)
set(codec_root "${CMAKE_CURRENT_BINARY_DIR}/codecs")
file(MAKE_DIRECTORY "${codec_root}")
function(extract_codec name digest)
  set(archive "${CMAKE_CURRENT_SOURCE_DIR}/build/${name}.tar.gz")
  file(SHA256 "${archive}" actual)
  if(NOT actual STREQUAL digest)
    message(FATAL_ERROR "Archive inattendue. Retéléchargez ${archive}.")
  endif()
  if(NOT EXISTS "${codec_root}/${name}/.extracted")
    execute_process(COMMAND "${CMAKE_COMMAND}" -E tar xzf "${archive}"
                    WORKING_DIRECTORY "${codec_root}" RESULT_VARIABLE status)
    if(NOT status EQUAL 0)
      message(FATAL_ERROR "Échec de l'extraction de ${name}")
    endif()
    file(TOUCH "${codec_root}/${name}/.extracted")
  endif()
endfunction()
extract_codec(libaom-3.15.3 12c01dc731ed7b5a999e28120b45bf58a002ba3435a4ba2cfbc1e084a27c9c04)
extract_codec(libavif-1.4.2 2b645287340ba5a631d268b551dc2d72bd73ac33335962dd36dcdb6d8366921d)
set(aom_src "${codec_root}/libaom-3.15.3")
set(avif_src "${codec_root}/libavif-1.4.2")
set(aom_lib "${codec_root}/aom/libaom.a")
set(avif_lib "${codec_root}/avif/libavif.a")
set(codec_args -DCMAKE_TOOLCHAIN_FILE=${CMAKE_TOOLCHAIN_FILE} -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF)
ExternalProject_Add(vita_aom
  SOURCE_DIR "${aom_src}" BINARY_DIR "${codec_root}/aom"
  CMAKE_ARGS ${codec_args} -DAOM_TARGET_CPU=generic -DCONFIG_MULTITHREAD=0
    -DCONFIG_AV1_ENCODER=0 -DCONFIG_RUNTIME_CPU_DETECT=0
    -DCONFIG_SIZE_LIMIT=1 -DDECODE_WIDTH_LIMIT=2048 -DDECODE_HEIGHT_LIMIT=2048
    -DENABLE_TESTS=OFF -DENABLE_EXAMPLES=OFF -DENABLE_TOOLS=OFF -DENABLE_APPS=OFF -DENABLE_DOCS=OFF
  BUILD_COMMAND "${CMAKE_COMMAND}" --build <BINARY_DIR> --target aom -j4
  BUILD_BYPRODUCTS "${aom_lib}" INSTALL_COMMAND "")
# libavif impose le PIC même pour ses archives statiques. vita-elf-create
# ne gère pas les relocalisations GOT générées par -fPIC sur cette cible.
file(WRITE "${codec_root}/avif-vita.cmake" "set(CMAKE_C_COMPILE_OPTIONS_PIC -fno-pic)\n")
ExternalProject_Add(vita_avif
  DEPENDS vita_aom
  SOURCE_DIR "${avif_src}" BINARY_DIR "${codec_root}/avif"
  CMAKE_ARGS ${codec_args} -DAVIF_CODEC_AOM=SYSTEM -DAVIF_CODEC_AOM_ENCODE=OFF
    -DCMAKE_PROJECT_INCLUDE=${codec_root}/avif-vita.cmake
    -DAOM_INCLUDE_DIR=${aom_src} -DAOM_LIBRARY=${aom_lib}
    -DAVIF_LIBYUV=OFF -DAVIF_LIBSHARPYUV=OFF -DAVIF_LIBXML2=OFF
  BUILD_COMMAND "${CMAKE_COMMAND}" --build <BINARY_DIR> --target avif_static -j4
  BUILD_BYPRODUCTS "${avif_lib}" INSTALL_COMMAND "")
add_dependencies(VitaKoel vita_avif)
target_include_directories(VitaKoel PRIVATE "${avif_src}/include")
target_link_libraries(VitaKoel PRIVATE "${avif_lib}" "${aom_lib}")
