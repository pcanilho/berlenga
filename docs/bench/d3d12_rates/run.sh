#!/usr/bin/env bash
# Builds the program and runs every case on several releases of WARP. Windows, Git Bash.
set -eu
cd "$(dirname "$0")"
export MSYS2_ARG_CONV_EXCL='*'
sdk=$(ls -d "/c/Program Files (x86)/Windows Kits/10/bin/"10.*/x64 | sort -V | tail -1)
ls "$sdk"/dxc.exe "$sdk"/fxc.exe
for shader in plain varyings discard; do
	defines=()
	[ $shader = varyings ] && defines=(/D VARYINGS=1 /D FACE=1)
	[ $shader = discard ] && defines=(/D DISCARD=1)
	for stage in vs ps; do
		"$sdk/dxc.exe" /nologo /T ${stage}_6_0 /E ${stage}_main "${defines[@]}" /Fo ${stage}_${shader}_60.cso floor.hlsl
		"$sdk/fxc.exe" /nologo /T ${stage}_5_1 /E ${stage}_main "${defines[@]}" /Fo ${stage}_${shader}_51.cso floor.hlsl > /dev/null
	done
done
cmd.exe /c build.bat
for version in ${WARP_VERSIONS:-1.0.23 1.0.13}; do
	curl -sSfL -o warp.zip "https://www.nuget.org/api/v2/package/Microsoft.Direct3D.WARP/$version"
	rm -rf warp && python -m zipfile -e warp.zip warp
	cp "$(find warp -path '*x64*' -name d3d10warp.dll | head -1)" .
	echo "== WARP $version"
	while read -r line; do
		[ -z "$line" ] && continue
		code=0
		timeout 60 ./d3d12_rates.exe $line > out.txt 2>&1 || code=$?
		echo "exit $code | $line | $(tr -d '\r' < out.txt | tr '\n' ' ')"
	done < cases.txt
done
