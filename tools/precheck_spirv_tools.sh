#!/usr/bin/env bash
# This file is part of Berlenga. SPDX-License-Identifier: MPL-2.0
# Prints the path of a spirv-val that knows every capability our glslang emits (tools/precheck.sh).
# A distribution's SPIRV-Tools lags the glslang in thirdparty/ (9 Dec: Ubuntu's 2025.1 rejects capability 5388,
# ShaderInvocationReorderEXT, as invalid), so this builds SPIRV-Tools at the Vulkan SDK tag thirdparty/README.md
# names for glslang, once, into ${XDG_CACHE_HOME:-~/.cache}/berlenga-spirv-tools/<tag>/.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
TAG=$(awk '/^## glslang/{f=1} f && /^- Version:/{print $3; exit}' "$ROOT/thirdparty/README.md")
[ -n "$TAG" ] || { echo "precheck_spirv_tools: no glslang version in thirdparty/README.md" >&2; exit 1; }
DEST=${XDG_CACHE_HOME:-$HOME/.cache}/berlenga-spirv-tools/$TAG
if [ ! -x "$DEST/bin/spirv-val" ]; then
	SRC=$(mktemp -d)
	echo "precheck_spirv_tools: building SPIRV-Tools $TAG (once, a few minutes)" >&2
	git clone -q --depth 1 --branch "$TAG" https://github.com/KhronosGroup/SPIRV-Tools.git "$SRC/SPIRV-Tools" >&2
	git clone -q --depth 1 --branch "$TAG" https://github.com/KhronosGroup/SPIRV-Headers.git "$SRC/SPIRV-Tools/external/spirv-headers" >&2
	cmake -S "$SRC/SPIRV-Tools" -B "$SRC/build" -DCMAKE_BUILD_TYPE=Release -DSPIRV_SKIP_TESTS=ON -DSPIRV_WERROR=OFF \
		-DSPIRV_SKIP_EXECUTABLES=OFF -DCMAKE_INSTALL_PREFIX="$DEST" >&2 >/dev/null
	cmake --build "$SRC/build" --target spirv-val -j"$(nproc)" >&2 >/dev/null
	mkdir -p "$DEST/bin"
	cp "$SRC/build/tools/spirv-val" "$DEST/bin/"
	rm -rf "$SRC"
fi
echo "$DEST/bin/spirv-val"
