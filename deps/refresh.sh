#!/bin/sh
# Re-vendor the headers and prebuilt libs under deps/ from sibling checkouts.
#
#   gl4es                 built for native + web (lib/libGL-native.a, libGL-web.a)
#   glues                 GLU-ES (lib/libglues-native.a, libglues-web.a)
#   opengl-for-mac        ANGLE dylibs for mac (libGLESv2/libEGL)
#
# Override the tree locations via env: GL4ES=... GLUES=... OGL_FOR_MAC=...
set -e
cd "$(dirname "$0")"

GL4ES=${GL4ES:-../../gl4es}
GLUES=${GLUES:-../../glues}
OGL_FOR_MAC=${OGL_FOR_MAC:-../../opengl-for-mac}

rm -rf gl4es/include
mkdir -p gl4es/lib glues/lib angle/lib-mac-arm64

cp -R "$GL4ES/include/." gl4es/include/
cp "$GL4ES/lib/libGL-native.a" "$GL4ES/lib/libGL-web.a" gl4es/lib/

cp "$GLUES/lib/libglues-native.a" "$GLUES/lib/libglues-web.a" glues/lib/

cp "$OGL_FOR_MAC/lib/libGLESv2.dylib" "$OGL_FOR_MAC/lib/libEGL.dylib" \
   angle/lib-mac-arm64/

echo "deps refreshed:"
find . -name "*.a" -o -name "*.dylib" | sort
