#!/bin/sh
# Builds Fratio (SteamOS on the Frame has gcc, cairo, Pango, xcb and Vulkan with their headers; SteamVR brings
# libopenvr_api). Also builds on any ARM64 Linux with those headers (GitHub's build machine): there it links against
# the OpenVR SDK's copy in third_party, and the program still loads SteamVR's own copy on the Frame at run time.
HERE=$(dirname "$(readlink -f "$0")")
cd "$HERE" || exit 1
VR=/opt/steamvr/bin/linuxarm64
LINKVR=$VR
[ -f "$VR/libopenvr_api.so" ] || LINKVR=third_party/openvr/lib/linuxarm64
if g++ -O2 -std=c++17 -Wall src/fratio.cpp src/vkupload.cpp -I third_party/openvr \
     $(pkg-config --cflags --libs pangocairo xcb vulkan) \
     -L"$LINKVR" -lopenvr_api -Wl,-rpath,"$VR" -Wl,--disable-new-dtags -lpthread -o fratio.new 2>build_err.txt; then
  mv -f fratio.new fratio && echo "built $(./fratio --version)"
else
  echo "build failed:"; tail -20 build_err.txt; exit 1
fi
