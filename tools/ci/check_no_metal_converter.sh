#!/bin/sh
# Scans built macOS PrismRT packages and wheels for Apple's Metal shader
# converter: file names, Mach-O load commands, symbols and strings.
#   sh check_no_metal_converter.sh <dir | *.tar.gz | *.tgz | *.whl | *.zip | file>...
# Exit 0: clean. Exit 1: at least one hit (listed). Exit 2: usage or tool error.
set -u
[ $# -gt 0 ] || { echo "usage: $0 <dir|archive|file>..." >&2; exit 2; }
for tool in otool nm strings find od tar unzip grep mktemp; do
    command -v "$tool" >/dev/null 2>&1 || { echo "missing tool: $tool" >&2; exit 2; }
done
work=$(mktemp -d "${TMPDIR:-/tmp}/prism-scan.XXXXXX") || exit 2
trap 'rm -rf "$work"' EXIT
trap 'exit 2' INT TERM
roots="$work/roots.txt"; files="$work/files.txt"; hits="$work/hits.txt"
: > "$roots"; : > "$hits"
api='IRCompiler[A-Z][A-Za-z]*|IRObject(CreateFrom[A-Za-z]*|Destroy|Get[A-Za-z]*)|IRRootSignature[A-Za-z]*|IRVersionedRootSignature[A-Za-z]*|IRShaderIdentifier[A-Za-z]*|IRMetalLib[A-Za-z]*|IRDescriptorTable[A-Za-z]*|IRRaytracing[A-Za-z]*|IRRayTracingPipelineConfiguration[A-Za-z]*|IRRuntime[A-Za-z]*|IRShaderReflection[A-Za-z]*|IRError(GetCode|GetPayload|Destroy|Create)|IRDispatchRaysArgument|IRBytecodeOwnership[A-Za-z]*'
sympat="(^|[^A-Za-z0-9_])_?($api)([^A-Za-z0-9_]|\$)"
# The variable name PRISM_METAL_IR_CONVERTER is not a pattern: every build
# carries it in the environment-variable table (core/environment_variables.h)
# that warns about unsupported overrides. The converter's own library names
# and API are what a build with the converter would contain.
strpat="metalirconverter|metal_irconverter|metal-shaderconverter|IR_PRIVATE_IMPLEMENTATION|$sympat"
hit() { printf '%s\n' "$1" >> "$hits"; printf 'HIT: %s\n' "$1"; }
n=0
for p in "$@"; do
    n=$((n + 1))
    case "$(basename "$p")" in *[Ii][Rr][Cc][Oo][Nn][Vv][Ee][Rr][Tt][Ee][Rr]*) hit "argument name: $p" ;; esac
    case "$p" in
        *.tar.gz|*.tgz) d="$work/x$n"; mkdir -p "$d"; tar -xzf "$p" -C "$d" || { echo "cannot extract $p" >&2; exit 2; }; printf '%s\n' "$d" >> "$roots" ;;
        *.whl|*.zip) d="$work/x$n"; mkdir -p "$d"; unzip -q "$p" -d "$d" || { echo "cannot extract $p" >&2; exit 2; }; printf '%s\n' "$d" >> "$roots" ;;
        *) [ -e "$p" ] || { echo "no such path: $p" >&2; exit 2; }; printf '%s\n' "$p" >> "$roots" ;;
    esac
done
: > "$files"
while IFS= read -r r; do
    find "$r" \( -iname '*irconverter*' -o -iname '*shaderconverter*' \) -print > "$work/names.txt"
    while IFS= read -r f; do hit "file name: $f"; done < "$work/names.txt"
    find "$r" -type f -print >> "$files"
done < "$roots"
macho=0; total=0
while IFS= read -r f; do
    total=$((total + 1))
    magic=$(od -An -N4 -tx1 "$f" 2>/dev/null | tr -d ' \n')
    case "$magic" in
        cffaedfe|cefaedfe|feedfacf|feedface|cafebabe|bebafeca) ;;
        *) if grep -I -q -E 'metal_irconverter|IR_PRIVATE_IMPLEMENTATION|IRCompilerCreate|IRDescriptorTableSetBuffer' "$f" 2>/dev/null; then hit "text content: $f"; fi; continue ;;
    esac
    otool -l "$f" > "$work/lc.txt" 2>/dev/null || continue
    macho=$((macho + 1))
    if grep -i -q 'irconverter' "$work/lc.txt"; then hit "load command: $f: $(grep -i 'irconverter' "$work/lc.txt" | head -3 | tr -s ' ' | tr '\n' ';')"; fi
    if nm -m -a "$f" 2>/dev/null | grep -E -q "$sympat"; then hit "symbol: $f: $(nm -m -a "$f" 2>/dev/null | grep -E "$sympat" | head -5 | tr -s ' ' | tr '\n' ';')"; fi
    if strings -a "$f" 2>/dev/null | grep -E -q "$strpat"; then hit "string: $f: $(strings -a "$f" 2>/dev/null | grep -E "$strpat" | head -5 | tr '\n' ';')"; fi
done < "$files"
echo "scanned $total files, $macho Mach-O"
if [ -s "$hits" ]; then echo "FAIL: $(wc -l < "$hits" | tr -d ' ') hit(s) for Apple's Metal shader converter" >&2; exit 1; fi
echo "clean: no Metal shader converter file, load command, symbol or string"
exit 0
