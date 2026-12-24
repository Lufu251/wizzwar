# Runs inside the small Ubuntu that scripts/release.sh sets up: builds the Linux version and runs all tests.
# $1: how many files to compile at the same time
set -eu
export DEBIAN_FRONTEND=noninteractive HOME=/root LC_ALL=C.UTF-8 PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin
if [ ! -e /packages-ready ]; then
    echo force-unsafe-io >/etc/dpkg/dpkg.cfg.d/fast # does not wait for the disk; an interrupted setup is started over anyway
    apt-get -o APT::Sandbox::User=root update -q
    apt-get -o APT::Sandbox::User=root install -yq --no-install-recommends ca-certificates g++-14 cmake ninja-build git curl zip unzip tar xz-utils pkg-config make patch perl python3 autoconf automake libtool \
        libx11-dev libxext-dev libxcursor-dev libxi-dev libxfixes-dev libxrandr-dev libxrender-dev libxtst-dev libxss-dev libwayland-dev libxkbcommon-dev libegl-dev libdrm-dev libgbm-dev \
        libasound2-dev libpulse-dev libpipewire-0.3-dev libdbus-1-dev libudev-dev libibus-1.0-dev
    touch /packages-ready
fi
export CC=gcc-14 CXX=g++-14 VCPKG_DISABLE_METRICS=1 VCPKG_MAX_CONCURRENCY="$1"
cd /src
# The C++ library goes into the program, so that it also starts where only an older one is installed
cmake --preset linux -DCMAKE_EXE_LINKER_FLAGS="-static-libstdc++ -static-libgcc" "-DVCPKG_INSTALL_OPTIONS=--clean-buildtrees-after-build;--clean-packages-after-build"
cmake --build --preset linux -j "$1"
scripts/test.sh
