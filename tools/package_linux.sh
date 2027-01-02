#!/bin/bash
# Build a Linux release tarball of the native GPU build.
#
#   tools/package_linux.sh 0.1.0
#
# Builds build/linux-release with the libraries looked up beside the binary
# ($ORIGIN/lib), then packs dist/EvolutionRecomp-linux-x86_64-v<version>.tar.gz:
#   turok_evolution, lib/ (DXC, the shader compiler), play.sh,
#   run_linux.py, LINUX.md, docs/GUIDE.md, THIRD_PARTY.md and the libraries' licenses.
# Needs DXVK's headers and dxc/ from LINUX.md (DEPS, default ../deps).
set -euo pipefail

version="${1:?usage: tools/package_linux.sh <version>}"
repo="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
deps="$(cd "${DEPS:-$repo/../deps}" && pwd)"
prefix="$deps/native"
name="EvolutionRecomp-linux-x86_64-v$version"
stage="$repo/dist/$name"

export PKG_CONFIG_PATH="$prefix/lib/pkgconfig:$prefix/lib/x86_64-linux-gnu/pkgconfig"
cmake -S "$repo" -B "$repo/build/linux-release" -DCMAKE_BUILD_TYPE=Release \
    -DXBOXRECOMP_GPU_NATIVE=ON -DRECOMP_REQUIRE_LIFTED=ON -DCMAKE_SKIP_BUILD_RPATH=ON \
    -DXBOXRECOMP_DXC_DIR="$deps/dxc" \
    -DCMAKE_BUILD_WITH_INSTALL_RPATH=ON '-DCMAKE_INSTALL_RPATH=$ORIGIN/lib' >/dev/null
cmake --build "$repo/build/linux-release" --parallel "$(nproc)"

binary="$repo/build/linux-release/turok_evolution"
if ! readelf -d "$binary" | grep -q 'RUNPATH.*\$ORIGIN/lib'; then
    echo "release binary does not look in \$ORIGIN/lib" >&2
    exit 1
fi

if [ -e "$stage" ]; then
    echo "$stage already exists; remove it or pick another version" >&2
    exit 1
fi
mkdir -p "$stage/lib" "$stage/licenses"
install -m 755 "$binary" "$stage/turok_evolution"
strip --strip-unneeded "$stage/turok_evolution"
install -m 755 "$deps/dxc/lib/libdxcompiler.so" "$stage/lib/libdxcompiler.so"
strip --strip-unneeded "$stage"/lib/*
install -m 755 "$repo/tools/run_linux.py" "$stage/run_linux.py"
install -m 644 "$repo/LINUX.md" "$stage/LINUX.md"
install -D -m 644 "$repo/docs/GUIDE.md" "$stage/docs/GUIDE.md"
for license in LLVM MS; do
    install -m 644 "$deps/dxc/LICENSE-$license.txt" "$stage/licenses/DXC-LICENSE-$license.txt"
done

install -m 755 "$repo/tools/play.sh" "$stage/play.sh"
install -m 755 "$repo/tools/install_linux_desktop.py" "$stage/install_linux_desktop.py"
install -m 644 "$repo/tools/evolutionrecomp.svg" "$stage/evolutionrecomp.svg"

cat > "$stage/THIRD_PARTY.md" <<EOF
# Third-party components

- DirectX Shader Compiler v1.8.2505.1 (Microsoft's Linux release), for the
  Vulkan renderer: lib/libdxcompiler.so. licenses/DXC-LICENSE-LLVM.txt and
  licenses/DXC-LICENSE-MS.txt.
  Source: https://github.com/microsoft/DirectXShaderCompiler

The game data is not included: play needs your own copy of the disc.
EOF

tar -C "$repo/dist" -czf "$repo/dist/$name.tar.gz" "$name"
(cd "$repo/dist" && sha256sum "$name.tar.gz" > "$name.tar.gz.sha256")
echo "$repo/dist/$name.tar.gz"
cat "$repo/dist/$name.tar.gz.sha256"
