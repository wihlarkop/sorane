# Pinned candidate profile only; this is not a DISC firmware compatibility claim.
TARGET = mipsel-linux-musl
OUTPUT = $(CURDIR)/output
GCC_VER = 11.2.0
BINUTILS_VER = 2.44
MUSL_VER = 1.2.6
GCC_CONFIG += --with-abi=32 --with-arch=mips32r2 --with-nan=2008 --with-fp-32=64 --with-odd-spreg-32
GCC_CONFIG += --disable-libquadmath --disable-libsanitizer --enable-languages=c
COMMON_CONFIG += MAKEINFO=true
