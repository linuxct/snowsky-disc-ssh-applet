SHELL := /bin/bash
.DELETE_ON_ERROR:
SDK := .build/sdk
SDK_REV := 8bee464a3ac0a2c090358fdd15612d5091be44c1
CROSS ?= mips-linux-gnu-
CC := $(CROSS)gcc
ABI := -EL -march=mips32r2 -mabi=32 -mhard-float -mfp64 -mnan=2008
ROOTFS ?= .build/root
LIB := $(ROOTFS)/usr/lib
DB := dropbear-2026.95
APP := card/disc-ssh
SQ := .build/stock.squashfs
HOOK := .build/S97disc-ssh
OUT := boot-2.73

.PHONY: all boot clean
all: disc-ssh.zip

.build $(APP) $(OUT):
	mkdir -p $@

echo_hash = echo '$(1)  $(2)' | sha256sum -c -

$(SDK)/.ready: Makefile | .build
	curl -fsSL https://codeload.github.com/linuxct/snowsky-disc-sdk/tar.gz/$(SDK_REV) -o .build/sdk.tar.gz
	$(call echo_hash,6ab2d74415c195007a261315860f6fa9e74ac312dec71ea4a4a38ab322f813ab,.build/sdk.tar.gz)
	mkdir -p $(SDK)
	tar xzf .build/sdk.tar.gz --strip-components=1 -C $(SDK) \
		snowsky-disc-sdk-$(SDK_REV)/{display.c,include}
	touch $@

.build/$(DB).tar.bz2: | .build
	curl -fsSL https://matt.ucc.asn.au/dropbear/releases/$(DB).tar.bz2 -o $@

.build/dropbearmulti: .build/$(DB).tar.bz2 dropbear-localoptions.h Makefile
	$(call echo_hash,931b8ed5e8f5493951af656bf0e52164e7cc49a073f8942fabb580472680ad36,$<)
	rm -rf .build/$(DB)
	tar xjf $< -C .build
	cp dropbear-localoptions.h .build/$(DB)/localoptions.h
	cd .build/$(DB) && CC='$(CC)' CFLAGS='-Os $(ABI)' ./configure --host=mipsel-linux-gnu \
		--disable-zlib --disable-syslog --disable-lastlog --disable-utmp --disable-utmpx \
		--disable-wtmp --disable-wtmpx --disable-shadow --quiet
	$(MAKE) -C .build/$(DB) PROGRAMS='dropbear dropbearkey' MULTI=1
	$(CROSS)strip -o $@ .build/$(DB)/dropbearmulti

.build/stock.zip: | .build
	curl -fsSL https://github.com/linuxct/snowsky-disc-firmware-archive/releases/download/2.73/SNOWSKY_DISC_update_20261216_v273_decrypted.zip -o $@

$(SQ): .build/stock.zip
	$(call echo_hash,cda3e49d1f45f58f981e899c6d61979d306d741a92899fad8cefc628d97e85ce,$<)
	unzip -p $< rootfs.squashfs > $@

.build/root/usr/lib/libdisc_hw.so.1: $(SQ)
	unsquashfs -no-progress -f -d .build/root $< usr/lib/libdisc_hw.so.1 usr/lib/libcrypto.so.1.1 usr/lib/libtinyalsa.so.1*

$(HOOK): S97disc-ssh.in .build/dropbearmulti
	sed "s/@DIGEST@/$$(sha256sum .build/dropbearmulti | cut -d' ' -f1)/" $< > $@
	chmod 755 $@

$(APP)/discssh: app.c payload.S $(HOOK) .build/dropbearmulti $(SDK)/.ready $(LIB)/libdisc_hw.so.1 Makefile | $(APP)
	$(CC) $(ABI) -Os -Wall -Wextra -Werror -D_FILE_OFFSET_BITS=64 -I$(SDK)/include \
		app.c payload.S $(SDK)/display.c -Wl,-rpath-link,$(LIB) -L$(LIB) -l:libdisc_hw.so.1 -l:libcrypto.so.1.1 -s -o $@

disc-ssh.zip: $(APP)/discssh app.json icon.png
	cp app.json icon.png $(APP)/
	cp .build/$(DB)/LICENSE $(APP)/Dropbear-LICENSE
	rm -f $@
	cd card && zip -q ../$@ $(notdir $(APP))/{app.json,icon.png,discssh,Dropbear-LICENSE}

boot: $(HOOK) $(SQ) build-boot.sh | $(OUT)
	bash build-boot.sh $(SQ) $(HOOK) $(OUT)

clean:
	rm -rf .build $(OUT)
	rm -f $(APP)/{app.json,icon.png,discssh,Dropbear-LICENSE} disc-ssh.zip disc-ssh.zip.sha256
