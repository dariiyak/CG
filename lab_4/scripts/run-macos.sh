#!/bin/bash
set -eo pipefail

LAB_ROOT="$(cd "$(dirname "$0")/.." && pwd)"
LAB_TOOLS="$(cd "$LAB_ROOT/.." && pwd)/.lab4-tools"
LAB_CMAKE="$LAB_TOOLS/cmake-3.31.8-macos-universal/CMake.app/Contents/bin"
export PATH="$LAB_CMAKE:$LAB_TOOLS:/opt/homebrew/bin:/usr/local/bin:$PATH"

LAB_SDK="${VULKAN_SDK:-$LAB_TOOLS/VulkanSDK/macOS}"
if [[ ! -x "$LAB_SDK/bin/glslc" && -z "${VULKAN_SDK:-}" ]]; then
    LAB_SDK="$HOME/VulkanSDK/1.4.321.0/macOS"
fi
if [[ ! -x "$LAB_SDK/bin/glslc" ]]; then
    echo "Vulkan SDK not found. Set VULKAN_SDK to its macOS directory." >&2
    exit 1
fi
export VULKAN_SDK="$LAB_SDK"
export PATH="$VULKAN_SDK/bin:$PATH"
export DYLD_LIBRARY_PATH="$VULKAN_SDK/lib${DYLD_LIBRARY_PATH:+:$DYLD_LIBRARY_PATH}"

cd "$LAB_ROOT"
build=build-debug
binary="$LAB_ROOT/$build/cg-lab4.app/Contents/MacOS/cg-lab4"
if [[ ! -x "$binary" ]]; then
    deps=()
    for name in glfw vk-bootstrap vulkanmemoryallocator imgui; do
        directory="$LAB_TOOLS/deps/$name"
        if [[ "$name" == imgui ]]; then directory="$LAB_TOOLS/deps/imgui-1.92.9"; fi
        if [[ -d "$directory" ]]; then
            key="$(printf '%s' "$name" | tr '[:lower:]' '[:upper:]')"
            deps+=("-DFETCHCONTENT_SOURCE_DIR_${key}=$directory")
        fi
    done
    cmake --preset debug "${deps[@]}"
    cmake --build "$build" --parallel
fi
exec "$binary" "$@"
