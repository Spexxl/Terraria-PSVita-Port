SHELL := /bin/bash
.DEFAULT_GOAL := help

.PHONY: help setup check smoke fetch-reference fetch-toolchain vita3k clean

help:
	@printf '%s\n' \
	  'Terraria PS Vita - available targets:' \
	  '' \
	  '  make setup            install/verify .NET, ILSpy, VitaSDK and Vita3K' \
	  '  make check            show the environment status' \
	  '  make smoke            build the smoke-test VPK (smoke/hello-vita)' \
	  '  make fetch-reference  clone the decompiled reference source' \
	  '  make fetch-toolchain  download the Mono/FNA reference toolchain (Stardew)' \
	  '  make vita3k           open Vita3K with project-local data' \
	  '  make vita3k ARGS="--firmware /path/PSVUPDAT.PUP"' \
	  '  make clean            remove build artifacts only' \
	  '' \
	  'Read README.md, docs/TOOLCHAIN.md and docs/VITA3K.md.'

setup:
	bash tools/install.sh

check:
	bash tools/check.sh

smoke:
	bash smoke/hello-vita/build.sh

fetch-reference:
	bash tools/fetch-reference.sh

fetch-toolchain:
	bash tools/fetch-reference-toolchain.sh

vita3k:
	bash tools/run-vita3k.sh $(ARGS)

clean:
	rm -rf smoke/hello-vita/build work/build
