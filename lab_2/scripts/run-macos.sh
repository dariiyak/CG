#!/bin/bash
set -euo pipefail
export PATH="/opt/homebrew/bin:/usr/local/bin:$PATH"
LAB_ROOT="$(cd "$(dirname "$0")/.." && pwd)"
LAB_SDK="${VULKAN_SDK:-$HOME/VulkanSDK/1.4.321.0/macOS}"
if [[ ! -f "$LAB_SDK/../setup-env.sh" ]]; then
  echo "Vulkan SDK not found. Install 1.4.321.0 or set VULKAN_SDK to its macOS directory." >&2
  exit 1
fi
# LunarG's environment script does not support nounset in all versions.
set +u
source "$LAB_SDK/../setup-env.sh"
set -u
cd "$LAB_ROOT"
if [[ ! -x build-debug/cg-lab2.app/Contents/MacOS/cg-lab2 ]]; then
  # Reuse installed source dependencies on this Mac; no download is needed.
  LAB_ORIGINAL="$HOME/Documents/ChatGPT/Компьютерная графика"
  LAB_CMAKE_ARGS=()
  for LAB_DEP in glfw vk-bootstrap vulkanmemoryallocator; do
    LAB_DEP_DIR="$LAB_ORIGINAL/build-debug/_deps/$LAB_DEP-src"
    if [[ -d "$LAB_DEP_DIR" ]]; then
      LAB_DEP_KEY="$(printf '%s' "$LAB_DEP" | tr '[:lower:]' '[:upper:]')"
      LAB_CMAKE_ARGS+=("-DFETCHCONTENT_SOURCE_DIR_$LAB_DEP_KEY=$LAB_DEP_DIR")
    fi
  done
  if [[ -d "$LAB_ORIGINAL/.local/deps/imgui-1.92.9" ]]; then
    LAB_CMAKE_ARGS+=("-DFETCHCONTENT_SOURCE_DIR_IMGUI=$LAB_ORIGINAL/.local/deps/imgui-1.92.9")
  fi
  cmake --preset debug "${LAB_CMAKE_ARGS[@]}"
  cmake --build build-debug --parallel
fi
exec "$LAB_ROOT/build-debug/cg-lab2.app/Contents/MacOS/cg-lab2" "$@"
