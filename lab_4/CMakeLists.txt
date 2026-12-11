cmake_minimum_required(VERSION 3.20)
if(POLICY CMP0135)
  cmake_policy(SET CMP0135 NEW)
endif()
include(FetchContent)

project(cg-lab4 LANGUAGES C CXX)

add_executable(${PROJECT_NAME} source/main.cpp source/graphics_internal.cpp source/application.cpp)

if(LINUX)
	target_compile_options(${PROJECT_NAME} PRIVATE -Wall -Wextra -Wno-missing-field-initializers)
elseif(APPLE)
	target_compile_options(${PROJECT_NAME} PRIVATE -Wall -Wextra -Wno-missing-field-initializers)
elseif(WIN32)
	if(MSVC)
		target_compile_options(${PROJECT_NAME} PRIVATE /W4 /wd4201)
		target_link_options(${PROJECT_NAME} PRIVATE /subsystem:windows /entry:mainCRTStartup)
	else()
		target_compile_options(${PROJECT_NAME} PRIVATE -Wall -Wextra -Wno-missing-field-initializers)
		target_link_options(${PROJECT_NAME} PRIVATE -mwindows)
	endif()
	target_compile_definitions(${PROJECT_NAME} PRIVATE -D_USE_MATH_DEFINES)
else()
	message(FATAL_ERROR "${CMAKE_SYSTEM_NAME} is not supported")
endif()

set_target_properties(${PROJECT_NAME} PROPERTIES CXX_STANDARD_REQUIRED TRUE CXX_STANDARD 20)

FetchContent_Declare(
	glfw
	GIT_REPOSITORY https://github.com/glfw/glfw.git
    GIT_SHALLOW TRUE
	GIT_TAG 3.5.1
)

FetchContent_Declare(
	vk-bootstrap
	GIT_REPOSITORY https://github.com/charles-lunarg/vk-bootstrap.git
    GIT_SHALLOW TRUE
	GIT_TAG v1.4.321
)

FetchContent_Declare(
	VulkanMemoryAllocator
	GIT_REPOSITORY https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator.git
    GIT_SHALLOW TRUE
	GIT_TAG v3.4.0
)

FetchContent_Declare(
	imgui
	URL https://codeload.github.com/ocornut/imgui/tar.gz/refs/tags/v1.92.9
    URL_HASH SHA256=af97ed649182c39314320514a672b82008ab462b9293fe23d37b30bfa5d05519
)

find_package(Vulkan 1.3 REQUIRED)

set(GLFW_LIBRARY_TYPE STATIC)
set(GLFW_BUILD_EXAMPLES OFF)
set(GLFW_BUILD_TESTS OFF)
set(GLFW_BUILD_DOCS OFF)

FetchContent_MakeAvailable(
	glfw
	vk-bootstrap
	VulkanMemoryAllocator
	imgui
)

target_link_libraries(${PROJECT_NAME} PRIVATE
	glfw
	Vulkan::Vulkan
	vk-bootstrap::vk-bootstrap
	GPUOpen::VulkanMemoryAllocator
)

target_include_directories(${PROJECT_NAME} PRIVATE ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
target_sources(${PROJECT_NAME} PRIVATE
	${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp
	${imgui_SOURCE_DIR}/backends/imgui_impl_vulkan.cpp
	${imgui_SOURCE_DIR}/imgui.cpp
	${imgui_SOURCE_DIR}/imgui_draw.cpp
	${imgui_SOURCE_DIR}/imgui_tables.cpp
	${imgui_SOURCE_DIR}/imgui_widgets.cpp
	${imgui_SOURCE_DIR}/imgui_demo.cpp
)

# Compile shaders
find_program(GLSLC_FOUND glslc HINTS "$ENV{VULKAN_SDK}/bin" REQUIRED)
if(GLSLC_FOUND)
	set(_SHADER_BINARIES)

	macro(compile_shader SHADER_FILE)
		set(SHADER_SOURCE ${CMAKE_SOURCE_DIR}/shaders/${SHADER_FILE})
		set(SHADER_BINARY ${SHADER_FILE}.spv)
		set(SHADER_BINARY_PATH ${CMAKE_CURRENT_BINARY_DIR}/shaders/${SHADER_BINARY})

		add_custom_command(
			OUTPUT ${SHADER_BINARY_PATH}
			COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_CURRENT_BINARY_DIR}/shaders
            COMMAND ${GLSLC_FOUND} ${SHADER_SOURCE} -o ${SHADER_BINARY_PATH}
            VERBATIM
			DEPENDS ${SHADER_SOURCE}
			COMMENT "Compiling ${SHADER_FILE} shader"
		)

		list(APPEND _SHADER_BINARIES ${SHADER_BINARY_PATH})
	endmacro()

	# To compile shader file, use compile_shader function with a file name
	# of a shader inside shaders directory. See example below:

	# compile_shader(example.vert)
    compile_shader(figure.vert)
	# compile_shader(example.frag)
    compile_shader(figure.frag)
    compile_shader(shadow.vert)

	add_custom_target(shaders DEPENDS ${_SHADER_BINARIES})
	add_dependencies(${PROJECT_NAME} shaders)
endif()
target_compile_definitions(${PROJECT_NAME} PRIVATE LAB_SHADER_DIR="${CMAKE_CURRENT_BINARY_DIR}/shaders")
if(APPLE)
  get_filename_component(VULKAN_LIBRARY_DIR "${Vulkan_LIBRARY}" DIRECTORY)
  set_target_properties(${PROJECT_NAME} PROPERTIES
    BUILD_RPATH "${VULKAN_LIBRARY_DIR}"
    MACOSX_BUNDLE TRUE
    MACOSX_BUNDLE_GUI_IDENTIFIER "edu.mai.yakovleva.lab4"
    MACOSX_BUNDLE_BUNDLE_NAME "CG Lab 4")
  get_filename_component(LAB_SDK_ROOT "${VULKAN_LIBRARY_DIR}" DIRECTORY)
  target_compile_definitions(${PROJECT_NAME} PRIVATE LAB_SDK_ROOT="${LAB_SDK_ROOT}")
endif()
include(CTest)
if(BUILD_TESTING)
  add_executable(math-tests tests/math_tests.cpp)
  target_compile_features(math-tests PRIVATE cxx_std_20)
  target_include_directories(math-tests PRIVATE source)
  add_test(NAME geometry-and-transforms COMMAND math-tests)
endif()
if(BUILD_TESTING)
  add_executable(lighting-tests tests/lighting_tests.cpp)
  target_compile_features(lighting-tests PRIVATE cxx_std_20)
  target_include_directories(lighting-tests PRIVATE source)
  add_test(NAME procedural-normals COMMAND lighting-tests)
endif()

target_include_directories(${PROJECT_NAME} PRIVATE third_party)
target_compile_definitions(${PROJECT_NAME} PRIVATE LAB_TEXTURE_PATH="${CMAKE_CURRENT_BINARY_DIR}/assets/albedo.png")
file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/assets)
configure_file(assets/albedo.png assets/albedo.png COPYONLY)
