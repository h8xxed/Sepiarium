#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Builds the Windows program from these sources and packs it, with the libraries it needs and their licences,
# into a ZIP that runs on any 64-bit Windows 10 or 11.
#
#   tools/win/build-windows.sh <output folder> [parallel jobs] [more CMake options...]
#
# Run it in the MSYS2 UCRT64 shell. Packages it needs:
#   pacman -S --needed git intltool mingw-w64-ucrt-x86_64-{gcc,pkgconf,cmake,autotools,ninja,gtkmm3,lcms2,fftw,lensfun,libiptcdata,libjxl,exiv2}
set -euo pipefail

[[ ${MSYSTEM:-} == UCRT64 && ${MINGW_PREFIX:-} == /ucrt64 ]] || { echo 'Run this script in MSYS2 UCRT64.' >&2; exit 1; }
[[ $# -ge 1 ]] || { sed -n '4,11s/^# \{0,1\}//p' "${BASH_SOURCE[0]}"; exit 2; }

source=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)
mkdir -p -- "$1"
out=$(cd -- "$1" && pwd)
jobs=${2:-$(nproc)}
shift $(($# > 1 ? 2 : 1))
exe=sepiarium
build=$out/build
app=$out/package/Sepiarium

# The compiler writes the names of some source files into the program: keep the folders of this computer out of them.
mkdir -p "$build"
: > "$build/neutral-paths.cmake"
for map in "$(cygpath -am "$MINGW_PREFIX")=ucrt64" "$(cygpath -am "$build")=build" "$(cygpath -am "$source")=sepiarium"; do
    echo "add_compile_options(\"\$<\$<COMPILE_LANGUAGE:C,CXX>:-ffile-prefix-map=$map>\")" >> "$build/neutral-paths.cmake"
    export CPPFLAGS="${CPPFLAGS:-} -ffile-prefix-map=$map" # for LibRaw, which has its own configure script
done

# UpdateInfo.cmake asks Git for the version unless the sources carry a ReleaseInfo.cmake.
if [[ -e $source/.git && ! -f $source/ReleaseInfo.cmake ]]; then
    export GIT_DIR=$(cygpath -am "$source/.git") GIT_WORK_TREE=$(cygpath -am "$source")
fi

cmake -S "$source" -B "$build" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++ \
    -DCMAKE_PROJECT_INCLUDE="$(cygpath -am "$build/neutral-paths.cmake")" \
    -DBUNDLE_BASE_INSTALL_DIR="$(cygpath -am "$app")" -DPE_EXE_NAME=$exe \
    -DCACHE_NAME_SUFFIX= -DPROC_TARGET_NUMBER=1 -DLENSFUNDBDIR=share/lensfun \
    -DWITH_SIMDE=OFF -DWITH_JXL=ON "$@"
cmake --build "$build" --parallel "$jobs"
rm -rf -- "$out/package"
cmake --install "$build"
mv -- "$app/WindowsInnoSetup.iss" "$out/" # for the installer, it names folders of this computer

# Libraries: everything the two programs, the GLib helpers and the image loaders of GTK import.
pixbuf=lib/gdk-pixbuf-2.0
helpers=(gdbus.exe gspawn-win64-helper.exe gspawn-win64-helper-console.exe)
ldd "$app/$exe.exe" "$app/$exe-cli.exe" "$MINGW_PREFIX/$pixbuf"/*/loaders/*.dll "${helpers[@]/#/$MINGW_PREFIX/bin/}" > "$build/libraries.log"
if grep -Ei 'not found|\?\?\?' "$build/libraries.log"; then
    echo 'A library was not found.' >&2
    exit 1
fi
awk '/=>/ {print $1}' "$build/libraries.log" | sort -fu | while read -r dll; do
    [[ ! -f $MINGW_PREFIX/bin/$dll ]] || cp -- "$MINGW_PREFIX/bin/$dll" "$app/"
done
cp -- "${helpers[@]/#/$MINGW_PREFIX/bin/}" "$app/"

# Data of the libraries.
mkdir -p "$app/lib" "$app/share/icons/Adwaita" "$app/share/lensfun" "$app/share/glib-2.0/schemas" "$app/share/gtk-3.0"
cp -R -- "$MINGW_PREFIX/$pixbuf" "$app/lib/"
find "$app/lib" -name '*.dll.a' -delete
sed -i '/^# LoaderDir/d' "$app/$pixbuf"/*/loaders.cache
cp -R -- "$MINGW_PREFIX/share/icons/Adwaita/symbolic" "$app/share/icons/Adwaita/"
cp -- "$MINGW_PREFIX/share/icons/Adwaita/index.theme" "$app/share/icons/Adwaita/"
cp -- "$MINGW_PREFIX/share/glib-2.0/schemas/gschemas.compiled" "$app/share/glib-2.0/schemas/"
printf '[Settings]\ngtk-button-images=1\n' > "$app/share/gtk-3.0/settings.ini"
shopt -s nullglob
lensfun=("$MINGW_PREFIX/share/lensfun/"*.xml)
((${#lensfun[@]})) || lensfun=("$MINGW_PREFIX/share/lensfun/version_1/"*.xml)
((${#lensfun[@]})) || { echo 'The Lensfun data was not found.' >&2; exit 1; }
cp -- "${lensfun[@]}" "$app/share/lensfun/"

# Licences of the libraries and the addresses of their sources.
licences=$app/licenses/libraries
mkdir -p "$licences"
list=$licences/README.txt
{
    echo 'Libraries and data in this package that come from MSYS2 (https://www.msys2.org/), unchanged.'
    echo 'Each line: package and version | licence | source code. The licence texts are in the folders next to this file.'
    echo
} > "$list"
field() { awk -v name="%$1%" '$0 == name {on = 1; next} /^$/ {on = 0} on {text = text (text ? "; " : "") $0} END {print text}' "$2/desc"; }
{
    for file in "$app"/*.dll "$app"/gdbus.exe "$app/$pixbuf"/*/loaders/*.dll; do
        case $file in */loaders/*) echo "ucrt64/${file#"$app"/}" ;; *) echo "ucrt64/bin/${file##*/}" ;; esac
    done
    echo ucrt64/share/icons/Adwaita/index.theme
    echo "${lensfun[0]#/}"
} | while read -r file; do
    owner=$(grep -lxF -- "$file" /var/lib/pacman/local/mingw-w64-ucrt-x86_64-*/files | head -1)
    [[ -n $owner ]] || { echo "No package owns $file" >&2; exit 1; }
    dirname -- "$owner"
done | sort -u | while read -r package; do
    name=$(field NAME "$package"); name=${name#mingw-w64-ucrt-x86_64-}
    version=$(field VERSION "$package")
    printf '%s %s | %s | https://repo.msys2.org/mingw/sources/%s-%s.src.tar.zst\n' "$name" "$version" \
        "$(field LICENSE "$package" | sed 's/spdx://g')" "$(field BASE "$package")" "${version/:/\~}" >> "$list"
    grep '^ucrt64/share/licenses/.*[^/]$' "$package/files" | while read -r text; do
        mkdir -p "$licences/$name"
        cp -- "/$text" "$licences/$name/"
    done || true
    if [[ ! -d $licences/$name ]]; then # the package has no licence file of its own
        [[ $(field LICENSE "$package") == *GPL-[23].0-or-later* ]] || { echo "No licence text for $name" >&2; exit 1; }
        mkdir "$licences/$name"
        cp -- "$source/LICENSE" "$licences/$name/GPL-3.0.txt"
    fi
done

version=$(sed -n 's/^#define RTVERSION "\(.*\)"/\1/p' "$build/rtgui/version.h")
zip=Sepiarium-$version-win64.zip
cp -- "$source/README.md" "$app/README.txt"
(cd "$out/package" && cmake -E tar cf "$(cygpath -am "$out/$zip")" --format=zip Sepiarium)
(cd "$out" && sha256sum "$zip" > "$zip.sha256")
echo "Program: $(cygpath -w "$app/$exe.exe")"
echo "Package: $(cygpath -w "$out/$zip")"
