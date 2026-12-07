cmake_minimum_required(VERSION 3.21.1)

option(ENABLE_VCPKG "Enable the vcpkg package manager" ON)
option(MACOS_BUNDLE "The executable when built on macOS will be created as an application bundle" OFF)
option(ALLOW_PORTABLE "Allow Cemu to be run in portable mode" ON)

# used by CI script to set version:
set(EMULATOR_VERSION_MAJOR "0" CACHE STRING "")
set(EMULATOR_VERSION_MINOR "0" CACHE STRING "")
set(EMULATOR_VERSION_PATCH "0" CACHE STRING "")

set(THREADS_PREFER_PTHREAD_FLAG true) # needs to be set before vcpkg

execute_process(
		COMMAND git log --format=%h -1
		WORKING_DIRECTORY ${CMAKE_CURRENT_LIST_DIR}
		OUTPUT_VARIABLE GIT_HASH
		OUTPUT_STRIP_TRAILING_WHITESPACE
)
add_definitions(-DEMULATOR_HASH=${GIT_HASH})

if(ANDROID)
	# O recompilador AArch64 (src/Cafe/HW/Espresso/Recompiler/BackendAArch64) reserva 3
	# registradores de CPU pra uso exclusivo próprio (x27/x28/x29) enquanto executa código
	# recompilado, e espera que QUALQUER função C++ chamada a partir desse código os
	# preserve intactos. A flag "-moutline-atomics" (ligada por padrão no NDK/Clang pra
	# armv8-a) faz o compilador, em qualquer arquivo .cpp normal, trocar operações
	# atômicas por chamadas para pequenas funções auxiliares do compiler-rt que usam uma
	# convenção de registradores NÃO PADRÃO - o registrador escolhido pra carregar o valor
	# atômico pode ser QUALQUER registrador de propósito geral, dependendo só de como o
	# compilador decidiu alocar aquela variável especificamente ali, sem nenhuma ideia de
	# que x27/28/29 são "reservados" por um código completamente não relacionado (o JIT).
	# Isso explica um padrão de corrupção intermitente e imprevisível (às vezes um
	# registrador reservado fica com lixo, às vezes outro) sem deixar rastro nenhum no
	# código-fonte pra buscar. Desabilitamos globalmente no build Android por segurança.
	add_compile_options(-mno-outline-atomics)
endif()

if (ENABLE_VCPKG)
	# check if vcpkg is shallow and unshallow it if necessary
	execute_process(
	COMMAND git rev-parse --is-shallow-repository
	WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}/dependencies/vcpkg
	OUTPUT_VARIABLE is_vcpkg_shallow
	OUTPUT_STRIP_TRAILING_WHITESPACE
    )

	if(is_vcpkg_shallow STREQUAL "true")
		message(STATUS "vcpkg is shallow. Unshallowing it now...")
		execute_process(
			COMMAND git fetch --unshallow
			WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}/dependencies/vcpkg"
			RESULT_VARIABLE result
			OUTPUT_VARIABLE output
		)
	endif()

	if(CMAKE_SYSTEM_NAME STREQUAL "Android")
		set(VCPKG_OVERLAY_PORTS "${CMAKE_CURRENT_LIST_DIR}/dependencies/vcpkg_overlay_ports")
	elseif(UNIX AND NOT APPLE)
		set(VCPKG_OVERLAY_PORTS "${CMAKE_CURRENT_LIST_DIR}/dependencies/vcpkg_overlay_ports_linux;${CMAKE_CURRENT_LIST_DIR}/dependencies/vcpkg_overlay_ports")
	elseif(APPLE)
		set(VCPKG_OVERLAY_PORTS "${CMAKE_CURRENT_LIST_DIR}/dependencies/vcpkg_overlay_ports_mac;${CMAKE_CURRENT_LIST_DIR}/dependencies/vcpkg_overlay_ports")
	else()
		set(VCPKG_OVERLAY_PORTS "${CMAKE_CURRENT_LIST_DIR}/dependencies/vcpkg_overlay_ports_win;${CMAKE_CURRENT_LIST_DIR}/dependencies/vcpkg_overlay_ports")
	endif()
	set(CMAKE_TOOLCHAIN_FILE "${CMAKE_CURRENT_SOURCE_DIR}/dependencies/vcpkg/scripts/buildsystems/vcpkg.cmake"
		CACHE STRING "Vcpkg toolchain file")
	# Set this so that all the various find_package() calls don't need an explicit
	# CONFIG option
	set(CMAKE_FIND_PACKAGE_PREFER_CONFIG TRUE)
	if (WIN32)
		set(VCPKG_TARGET_TRIPLET "x64-windows-static" CACHE STRING "")
	endif()
endif()

project(Cemu VERSION 2.0.0)

list(APPEND CMAKE_MODULE_PATH "${PROJECT_SOURCE_DIR}/cmake")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

add_compile_definitions($<$<CONFIG:Debug>:CEMU_DEBUG_ASSERT>) # if build type is debug, set CEMU_DEBUG_ASSERT

add_definitions(-DEMULATOR_VERSION_MAJOR=${EMULATOR_VERSION_MAJOR})
add_definitions(-DEMULATOR_VERSION_MINOR=${EMULATOR_VERSION_MINOR})
add_definitions(-DEMULATOR_VERSION_PATCH=${EMULATOR_VERSION_PATCH})

set_property(GLOBAL PROPERTY USE_FOLDERS ON)

# enable link time optimization for release builds
# Android: uma build Debug (-O0) deixa o emulador inutilizavel de lento; forca otimizacao tambem no Debug.
if (ANDROID)
	set(CMAKE_CXX_FLAGS_DEBUG "-O2 -g")
	set(CMAKE_C_FLAGS_DEBUG "-O2 -g")
endif()
set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)
set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELWITHDEBINFO ON)

if (MSVC)
	set_property(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} PROPERTY VS_STARTUP_PROJECT CemuBin)
	# floating point model: precise, fiber safe optimizations
	add_compile_options(/EHsc /fp:precise)
	if (CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
		# Speeds up static linking (especially helpful in incremental compilation)
		if((CMAKE_LINKER MATCHES ".*lld-link.*") AND (CMAKE_AR MATCHES ".*llvm-lib.*"))
			set_property(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} PROPERTY STATIC_LIBRARY_OPTIONS /llvmlibthin)
		endif()
  	else()
	  add_compile_options(/GT)
	endif()
	# enable additional optimization flags for release builds
	add_compile_options($<$<CONFIG:Release,RelWithDebInfo>:/Oi>) # enable intrinsic functions
	add_compile_options($<$<CONFIG:Release,RelWithDebInfo>:/Ot>) # favor speed
endif()

if(CMAKE_GENERATOR STREQUAL "Xcode")
	set_property(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} PROPERTY XCODE_STARTUP_PROJECT CemuBin)
endif()

if (APPLE)
    enable_language(OBJC OBJCXX)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "13.4")
endif()

if (UNIX AND NOT APPLE AND NOT ANDROID)
	option(ENABLE_WAYLAND "Build with Wayland support" ON)
	option(ENABLE_FERAL_GAMEMODE "Enables Feral Interactive GameMode Support" ON)
	option(ENABLE_BLUEZ "Build with Bluez support" ON)
endif()

if (APPLE)
    set(ENABLE_METAL_DEFAULT ON)
	set(ENABLE_OPENGL_DEFAULT OFF)
else()
    set(ENABLE_METAL_DEFAULT OFF)
	set(ENABLE_OPENGL_DEFAULT ON)
endif()

option(ENABLE_OPENGL "Enables the OpenGL backend" ${ENABLE_OPENGL_DEFAULT})
option(ENABLE_VULKAN "Enables the Vulkan backend" ON)
option(ENABLE_METAL "Enables the Metal backend" ${ENABLE_METAL_DEFAULT})
option(ENABLE_DISCORD_RPC "Enables the Discord Rich Presence feature" ON)

if (ENABLE_METAL AND NOT APPLE)
    message(FATAL_ERROR "Metal backend is only supported on Apple platforms")
endif()

# input backends
if (WIN32)
	option(ENABLE_XINPUT "Enables the usage of XInput" ON)
	option(ENABLE_DIRECTINPUT "Enables the usage of DirectInput" ON)
	add_compile_definitions(HAS_DIRECTINPUT)
endif()

option(ENABLE_HIDAPI "Build with HIDAPI" ON)
option(ENABLE_SDL "Enables the SDLController backend" ON)
option(ENABLE_LIBUSB "Build with libusb support" ON)

if (ENABLE_LIBUSB)
	add_compile_definitions(HAS_LIBUSB)
endif()

# audio backends
if (WIN32)
	option(ENABLE_DIRECTAUDIO "Enables the directaudio backend" ON)
	option(ENABLE_XAUDIO "Enables the xaudio backend" ON)
endif()
option(ENABLE_CUBEB "Enabled cubeb backend" ON)

option(ENABLE_WXWIDGETS "Build with wxWidgets UI (Currently required)" ON)

find_package(Threads REQUIRED)
find_package(pugixml REQUIRED)
find_package(RapidJSON REQUIRED)
find_package(Boost COMPONENTS program_options filesystem nowide context iostreams REQUIRED)
find_package(libzip REQUIRED)
find_package(glslang REQUIRED)
find_package(ZLIB CONFIG QUIET) # vcpkg ships a ZLIB config package; prefer it over CMake's bundled Module-mode FindZLIB, which can silently fail to produce the ZLIB::ZLIB target / legacy vars on some Android+vcpkg toolchain combos
if(NOT ZLIB_FOUND AND NOT TARGET ZLIB::ZLIB)
	find_package(ZLIB REQUIRED) # fall back to normal (Module-mode) lookup
endif()
# Workaround: on some platforms (notably Android via vcpkg+NDK), find_package(ZLIB)
# only sets the legacy ZLIB_LIBRARY/ZLIB_INCLUDE_DIR variables and does NOT create
# the modern imported target ZLIB::ZLIB. CURL's vcpkg CURLTargets.cmake references
# ZLIB::ZLIB directly (without calling find_dependency(ZLIB) itself), so if the
# target is missing at this point the configure step fails with:
#   "The link interface of target \"CURL::libcurl_static\" contains: ZLIB::ZLIB
#    but the target was not found."
# Manually create the imported target from the legacy variables as a fallback.
if(NOT TARGET ZLIB::ZLIB)
	if(NOT ZLIB_LIBRARY OR NOT ZLIB_INCLUDE_DIR)
		# Last resort: search directly for the library/headers that vcpkg just installed
		# for the active triplet (e.g. .../vcpkg_installed/arm64-android-release).
		find_library(ZLIB_LIBRARY NAMES z zlib libz PATHS ${CMAKE_PREFIX_PATH} ${CMAKE_FIND_ROOT_PATH} PATH_SUFFIXES lib)
		find_path(ZLIB_INCLUDE_DIR NAMES zlib.h PATHS ${CMAKE_PREFIX_PATH} ${CMAKE_FIND_ROOT_PATH} PATH_SUFFIXES include)
	endif()
	if(NOT ZLIB_LIBRARY OR NOT ZLIB_INCLUDE_DIR)
		message(FATAL_ERROR "ZLIB was found by find_package(ZLIB) but neither the ZLIB::ZLIB target nor the legacy ZLIB_LIBRARY/ZLIB_INCLUDE_DIR variables are available, and the manual fallback search also failed; cannot build a fallback ZLIB::ZLIB target. (ZLIB_LIBRARY='${ZLIB_LIBRARY}', ZLIB_INCLUDE_DIR='${ZLIB_INCLUDE_DIR}')")
	endif()
	add_library(ZLIB::ZLIB UNKNOWN IMPORTED)
	set_target_properties(ZLIB::ZLIB PROPERTIES
		IMPORTED_LOCATION "${ZLIB_LIBRARY}"
		INTERFACE_INCLUDE_DIRECTORIES "${ZLIB_INCLUDE_DIR}")
	message(STATUS "ZLIB::ZLIB imported target was missing after find_package(ZLIB); created it manually (ZLIB_LIBRARY=${ZLIB_LIBRARY}, ZLIB_INCLUDE_DIR=${ZLIB_INCLUDE_DIR})")
endif()
find_package(zstd MODULE REQUIRED) # MODULE so that zstd::zstd is available
find_package(OpenSSL COMPONENTS Crypto SSL REQUIRED)
find_package(CURL REQUIRED) # must come after ZLIB: CURLTargets.cmake references ZLIB::ZLIB without calling find_dependency(ZLIB)
find_package(glm REQUIRED)
find_package(fmt 12.1 REQUIRED)
find_package(PNG REQUIRED)

if(ENABLE_SDL)
	find_package(SDL3 REQUIRED CONFIG REQUIRED COMPONENTS SDL3)
	add_compile_definitions(HAS_SDL)
endif()

# glslang versions older than 11.11.0 define targets without a namespace
if (NOT TARGET glslang::SPIRV AND TARGET SPIRV)
	add_library(glslang::SPIRV ALIAS SPIRV)
endif()

if (UNIX AND NOT APPLE AND NOT ANDROID)
	find_package(X11 REQUIRED)
	if (ENABLE_WAYLAND)
		find_package(Wayland REQUIRED Client)
		find_package(WaylandScanner REQUIRED)
		find_package(WaylandProtocols 1.15 REQUIRED)

		ecm_add_wayland_client_protocol(WAYLAND_PROTOCOL_SRCS
			PROTOCOL "${WaylandProtocols_DATADIR}/stable/viewporter/viewporter.xml"
			BASENAME viewporter)
		add_library(CemuWaylandProtocols STATIC ${WAYLAND_PROTOCOL_SRCS})
		target_include_directories(CemuWaylandProtocols PUBLIC "${CMAKE_CURRENT_BINARY_DIR}")
		target_include_directories(CemuWaylandProtocols PRIVATE ${Wayland_INCLUDE_DIRS})
		add_compile_definitions(HAS_WAYLAND)
	endif()
	find_package(GTK3 REQUIRED)

	if(ENABLE_BLUEZ)
		find_package(bluez REQUIRED)
		set(SUPPORTS_WIIMOTE ON)
		add_compile_definitions(HAS_BLUEZ)
	endif()

endif()

if (ENABLE_VULKAN)
	include_directories("dependencies/Vulkan-Headers/include")
	add_compile_definitions(ENABLE_VULKAN)
	add_compile_definitions(VK_NO_PROTOTYPES)
	if(ANDROID)
		# Precisa estar definido ANTES de qualquer #include <vulkan/vulkan.h> (inclusive os headers do
		# frame-generation, que incluem vulkan.h antes de VulkanAPI.h) senao vulkan_android.h nao entra.
		add_compile_definitions(VK_USE_PLATFORM_ANDROID_KHR)
	endif()
endif()

if (ENABLE_OPENGL)
	# No Android o OpenGL ES e carregado em runtime (dlopen libEGL.so/libGLESv3.so), entao nao ha
	# biblioteca OpenGL para o CMake encontrar - find_package(OpenGL) falharia no NDK.
	if (NOT ANDROID)
		find_package(OpenGL REQUIRED)
	endif()
	add_compile_definitions(ENABLE_OPENGL)
endif()

if (ENABLE_METAL)
    include_directories(${CMAKE_SOURCE_DIR}/dependencies/metal-cpp)

    add_compile_definitions(ENABLE_METAL)
endif()

if (ENABLE_DISCORD_RPC)
	add_compile_definitions(ENABLE_DISCORD_RPC)
endif()

if (ENABLE_HIDAPI)
	set(SUPPORTS_WIIMOTE ON)
	add_compile_definitions(HAS_HIDAPI)
endif ()

if(UNIX AND NOT APPLE AND NOT ANDROID)
	if(ENABLE_FERAL_GAMEMODE)
		add_compile_definitions(ENABLE_FERAL_GAMEMODE)
		add_subdirectory(dependencies/gamemode EXCLUDE_FROM_ALL)
		target_include_directories(gamemode INTERFACE ./dependencies/gamemode/lib)
	endif()
endif()

# FSR3 Frame Generation - incondicional (roda em qualquer plataforma
# com Vulkan, incluindo Android)
# (os fontes de dependencies/ffx-frame-generation/src sao compilados direto dentro do CemuCafe,
# ver src/Cafe/CMakeLists.txt - como static lib separada eles nao enxergam os headers do Cemu)

if (ENABLE_WXWIDGETS)
	find_package(wxWidgets 3.3 REQUIRED COMPONENTS base core gl propgrid xrc)
endif()

if (ENABLE_CUBEB)
	if (NOT ENABLE_VCPKG)
	    find_package(cubeb)
	endif()
	if (NOT cubeb_FOUND)
		option(BUILD_TESTS "" OFF)
		option(BUILD_TOOLS "" OFF)
		option(BUNDLE_SPEEX "" OFF)
		set(USE_WINMM OFF CACHE BOOL "")
		add_subdirectory("dependencies/cubeb" EXCLUDE_FROM_ALL SYSTEM)
		set_property(TARGET cubeb PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
		add_library(cubeb::cubeb ALIAS cubeb)
	endif()
	add_compile_definitions("HAS_CUBEB=1")
endif()

add_subdirectory("dependencies/ih264d" EXCLUDE_FROM_ALL)

if (CMAKE_OSX_ARCHITECTURES)
	set(CEMU_ARCHITECTURE ${CMAKE_OSX_ARCHITECTURES})
else()
	set(CEMU_ARCHITECTURE ${CMAKE_SYSTEM_PROCESSOR})
endif()
if(CEMU_ARCHITECTURE MATCHES "(aarch64)|(AARCH64)|(arm64)|(ARM64)")
	add_subdirectory("dependencies/xbyak_aarch64" EXCLUDE_FROM_ALL)
endif()

find_package(ZArchive QUIET)
if (NOT ZArchive_FOUND)
	add_subdirectory("dependencies/ZArchive" EXCLUDE_FROM_ALL)
endif()

if(ANDROID AND CMAKE_SYSTEM_PROCESSOR MATCHES "(aarch64)|(AARCH64)")
	add_subdirectory("dependencies/libadrenotools" EXCLUDE_FROM_ALL)
endif()

add_subdirectory(src)
