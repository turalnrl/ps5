#!/bin/bash
# brauzer.elf hazir olandan sonra PKG yigir
set -e
ROOT=$PWD
curl -sL -o /tmp/oo.tgz https://github.com/OpenOrbis/OpenOrbis-PS4-Toolchain/releases/download/v0.5.4/toolchain-llvm-18.tar.gz
mkdir -p /tmp/oo && tar xzf /tmp/oo.tgz -C /tmp/oo
T=/tmp/oo/OpenOrbis/PS4Toolchain
B=$T/bin/linux
export OO_PS4_TOOLCHAIN=$T DOTNET_SYSTEM_GLOBALIZATION_INVARIANT=1
ID=IV0000-BRZR00001_00-BRAUZER000000000


# PkgTool ucun kohne OpenSSL lazimdir
curl -sfL -o /tmp/ssl.deb https://archive.ubuntu.com/ubuntu/pool/main/o/openssl/libssl1.1_1.1.1f-1ubuntu2_amd64.deb
dpkg -x /tmp/ssl.deb /tmp/ssl
export LD_LIBRARY_PATH=/tmp/ssl/usr/lib/x86_64-linux-gnu

rm -rf pkgbuild && mkdir -p pkgbuild/assets pkgbuild/sce_sys/about pkgbuild/sce_module
cp brauzer.elf pkgbuild/assets/
cp $T/samples/hello_world/sce_module/*.prx pkgbuild/sce_module/
cp $T/samples/hello_world/sce_sys/about/right.sprx pkgbuild/sce_sys/about/
if [ -f icon0.png ]; then cp icon0.png pkgbuild/sce_sys/; else cp $T/samples/hello_world/sce_sys/icon0.png pkgbuild/sce_sys/; fi
cd pkgbuild

clang-18 --target=x86_64-pc-freebsd12-elf -fPIC -funwind-tables -isysroot $T -isystem $T/include -c $ROOT/launcher.c -o launcher.o
ld.lld-18 -m elf_x86_64 -pie --script $T/link.x --eh-frame-hdr -L$T/lib launcher.o $T/lib/crt1.o -o launcher.elf -lc -lkernel -lSceSystemService
$B/create-fself -in=launcher.elf -out=launcher.oelf --eboot eboot.bin --paid 0x3800000000000011

P=sce_sys/param.sfo
$B/PkgTool.Core sfo_new $P
set_i() { $B/PkgTool.Core sfo_setentry $P $1 --type Integer --maxsize 4 --value $2; }
set_s() { $B/PkgTool.Core sfo_setentry $P $1 --type Utf8 --maxsize $2 --value "$3"; }
set_i APP_TYPE 1; set_i ATTRIBUTE 0; set_i DOWNLOAD_DATA_SIZE 0; set_i SYSTEM_VER 0
set_s APP_VER 8 1.00; set_s VERSION 8 1.00; set_s CATEGORY 4 gd
set_s CONTENT_ID 48 $ID; set_s TITLE 128 Brauzer; set_s TITLE_ID 12 BRZR00001

$B/create-gp4 -out pkg.gp4 --content-id=$ID --files "eboot.bin sce_sys/about/right.sprx sce_sys/param.sfo sce_sys/icon0.png $(echo sce_module/*.prx) assets/brauzer.elf"
$B/PkgTool.Core pkg_build pkg.gp4 .
