#!/bin/sh
# Keep the Graphviz WebAssembly plugin local to the server at runtime.
set -eu
version=0.3.8
sha=d30c07d02762f74fa24493bc34a7e0c309444efe29bd0bf09bb918e41d0286ba
dest=".build/typst-packages/preview/diagraph/$version"
mkdir -p "$dest"
archive=$(mktemp)
trap 'rm -f "$archive"' EXIT
curl -fsSL --retry 3 "https://packages.typst.org/preview/diagraph-$version.tar.gz" -o "$archive"
echo "$sha  $archive" | sha256sum -c -
tar -xzf "$archive" -C "$dest"
