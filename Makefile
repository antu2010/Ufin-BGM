# Self-contained Ufin-BGM workspace. AudioBridge is vendored in ./audiobridge.
.PHONY: all module sdk plugin sdk-install examples package test clean check-env

DIST := $(CURDIR)/dist/sd
AROMA := $(DIST)/wiiu/environments/aroma

all: module sdk plugin

module:
	$(MAKE) -C audiobridge/module

sdk:
	$(MAKE) -C audiobridge/sdk

plugin: sdk
	$(MAKE) -C ufin-bgm

# Optional global install for external projects; this workspace links locally.
sdk-install: sdk
	$(MAKE) -C audiobridge/sdk install

examples: sdk
	$(MAKE) -C audiobridge/examples/pcm_test_plugin
	$(MAKE) -C audiobridge/examples/mic_test_plugin

package: all
	mkdir -p $(AROMA)/modules $(AROMA)/plugins $(DIST)/wiiu/apps/ufin
	cp audiobridge/module/homebrew_audiobridge.wms $(AROMA)/modules/
	cp ufin-bgm/ufin_background_music.wps $(AROMA)/plugins/
	@echo "delete this file to switch AudioBridge/Ufin-BGM SD logging off" > $(DIST)/wiiu/apps/ufin/audiobridge_log.on
	@echo "Copy $(DIST)/* onto the SD-card root."

test:
	$(MAKE) -C audiobridge host-tests
	bash tests/host/run_bgm_tests.sh

check-env:
	bash tools/verify-toolchain.sh

clean:
	$(MAKE) -C audiobridge clean
	$(MAKE) -C ufin-bgm clean
	rm -rf tests/host/build dist
