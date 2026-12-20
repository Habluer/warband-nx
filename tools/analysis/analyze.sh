#!/bin/bash
# Analyze Warband Linux build: analyze.sh <game_dir> <out_dir>
G="$1"; O="$2"; mkdir -p "$O/imports" "$O/exports"
cd "$G" || exit 1

{
  echo "== game dir: $G"; du -sh . ; echo
  echo "== ELF files"; find . -type f -exec sh -c 'file -b "$1" | grep -q ELF && echo "$1"' _ {} \; | sort
} > "$O/00_files.txt"

find . -type f -exec sh -c 'file "$1" | grep -E "ELF|PE32"' _ {} \; | sort > "$O/01_file_types.txt"
ls -la > "$O/02_listing.txt"
cat ./*.txt 2>/dev/null | grep -iE 'version|1\.1[0-9][0-9]' | head -20 > "$O/03_version_hints.txt"

for f in $(find . -type f -exec sh -c 'file -b "$1" | grep -q ELF && echo "$1"' _ {} \;); do
  n=$(echo "$f" | sed 's|^\./||; s|/|_|g')
  {
    echo "### $f"; file "$f"; ls -la "$f"; echo
    readelf -h "$f"; echo; readelf -S -W "$f"; echo; readelf -d "$f"
    echo; echo "symtab: $(readelf -W -s "$f" 2>/dev/null | awk '/Symbol table .\.symtab/{s=1;next} /Symbol table/{s=0} s && /:/' | wc -l)"
    echo "dynsym: $(readelf -W --dyn-syms "$f" 2>/dev/null | grep -c ':')"
    echo "debug sections:"; readelf -S -W "$f" | grep -E '\.debug|\.stab' || echo "  none"
  } > "$O/elf_$n.txt" 2>&1
  nm -D --undefined-only "$f" > "$O/imports/$n.undef.txt" 2>/dev/null
  nm -DC --defined-only "$f" > "$O/exports/$n.defined.txt" 2>/dev/null
done
