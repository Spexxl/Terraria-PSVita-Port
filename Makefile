SHELL := /bin/bash
.DEFAULT_GOAL := help

.PHONY: smoke-gxm-native test-gxm-native test-gxm-managed test-gxm-compiled-effect test-gxm-managed-effect test-gxm-oracle inspect-gxm-effects probe-gxm-compiler clean-gxm
.PHONY: help setup check smoke smoke-gxm fetch-reference fetch-toolchain fetch-firmware install-firmware install-virtual vita3k vita3k-virtual vita3k-stop vita3k-screenshot builder-help extract decompile build-managed rebuild-managed build-vita-managed rebuild-vita-managed test-vita-managed aot-managed runtime-vpk runtime-gxm-vpk vita3k-game vita3k-mono-probe clean

help:
	@printf '%s\n' \
	  'Terraria PS Vita - available targets:' \
	  '' \
	  '  make setup             install/verify .NET, ILSpy, VitaSDK and Vita3K' \
	  '  make check             show the environment status' \
	  '  make smoke             build the smoke-test VPK (smoke/hello-vita)' \
	  '  make smoke-gxm         build the GXM renderer probe without OpenGL' \
	  '  make smoke-gxm-native  build the direct SceGxm test VPK' \
	  '  make test-gxm-native   verify direct SceGxm on a private Vita3K display' \
	  '  make test-gxm-managed  verify Mono FNA3D calls reach SceGxm in Vita3K' \
	  '  make inspect-gxm-effects extract XNA effect passes and compile SPIR-V intermediates' \
	  '  make probe-gxm-compiler  measure GXP compiler coverage for the extracted effects' \
	  '  make test-gxm-compiled-effect draw the compiled ScreenShader stage in Vita3K' \
	  '  make test-gxm-managed-effect apply the original ScreenShader effect from Mono' \
	  '  make test-gxm-oracle        compare Vita3K GXM output vs host oracle (ORACLE_CASE, ORACLE_TOLERANCE)' \
	  '  make clean-gxm         remove GXM builds and test captures' \
	  '  make builder-help      show the Phase 1 builder options' \
	  '  make extract           extract embedded DLLs/resources from Terraria.exe' \
	  '  make decompile         extract + decompile Terraria and ReLogic' \
	  '  make build-managed     extract + decompile + managed build' \
	  '  make rebuild-managed   managed build only (existing decompiled tree)' \
	  '  make build-vita-managed    extract + decompile + apply FNA/Vita profile + build' \
	  '  make rebuild-vita-managed  reapply FNA/Vita profile and build existing tree' \
	  '  make test-vita-managed     check Vita services using host Mono (after build)' \
	  '  make aot-managed           full AOT + ARM objects for FNA/ReLogic/Terraria' \
	  '  make runtime-vpk          build the local Mono/FNA Vita launcher' \
	  '  make runtime-gxm-vpk      build the runtime with the native SceGxm backend (TERRARIA_GXM=1)' \
	  '  make vita3k-game          stage and run the built game in isolated Vita3K' \
	  '  make vita3k-mono-probe    verify Mono and managed file IO in Vita3K' \
	  '  make fetch-reference   clone the decompiled reference source' \
	  '  make fetch-toolchain   download the Mono/FNA reference toolchain (Stardew)' \
	  '  make fetch-firmware    download official PS Vita firmware + fonts' \
	  '  make install-firmware  download and install firmware + fonts into Vita3K' \
	  '  make install-virtual   install the headless-display input tools (xdotool)' \
	  '  make vita3k            open Vita3K on the real display' \
	  '  make vita3k-virtual    start the private headless display' \
	  '  make vita3k-stop       stop the private display and Vita3K' \
	  '  make vita3k-screenshot capture the visible app window' \
	  '  make vita3k ARGS="--firmware /path/PSVUPDAT.PUP"' \
	  '  make clean             remove build artifacts only' \
	  '' \
	  'For headless automation, use tools/vita3k-virtual.sh run -r TITLEID.'

setup:
	bash tools/install.sh

check:
	bash tools/check.sh

smoke:
	bash smoke/hello-vita/build.sh

smoke-gxm:
	bash smoke/gxm-vita/build.sh

smoke-gxm-native:
	bash smoke/gxm-vita/build-native.sh

test-gxm-native: smoke-gxm-native
	bash smoke/gxm-vita/test-native.sh

test-gxm-managed:
	bash smoke/gxm-vita/test-native.sh --managed

test-gxm-compiled-effect:
	bash smoke/gxm-vita/test-native.sh --effect

test-gxm-managed-effect:
	bash smoke/gxm-vita/test-native.sh --managed-effect

ORACLE_CASE ?= SpriteEffect
ORACLE_TOLERANCE ?= 4

test-gxm-oracle:
	bash tools/gxm-ab-oracle.sh --case $(ORACLE_CASE) --tolerance $(ORACLE_TOLERANCE)

inspect-gxm-effects:
	bash tools/gxm-effects/inspect-effects.sh

probe-gxm-compiler: inspect-gxm-effects
	bash tools/gxm-effects/probe-compiler.sh

builder-help:
	@source tools/env.sh && dotnet run --project builder -c Release -- --help

extract:
	@source tools/env.sh && dotnet run --project builder -c Release -- --extract-only

decompile:
	@source tools/env.sh && dotnet run --project builder -c Release -- --decompile-only

build-managed:
	@source tools/env.sh && dotnet run --project builder -c Release -- --managed-only

rebuild-managed:
	@source tools/env.sh && dotnet run --project builder -c Release -- --build-only

build-vita-managed:
	@source tools/env.sh && dotnet run --project builder -c Release -- --vita --managed-only $(ARGS)

rebuild-vita-managed:
	@source tools/env.sh && dotnet run --project builder -c Release -- --vita --build-only $(ARGS)

test-vita-managed:
	bash tests/vita-managed/run.sh

aot-managed:
	bash tools/aot-managed.sh

runtime-vpk:
	bash tools/build-runtime.sh

runtime-gxm-vpk:
	TERRARIA_GXM=1 bash tools/build-runtime.sh

vita3k-game: runtime-vpk
	python3 tools/stage-vita3k.py
	bash tools/vita3k-virtual.sh run --frontend sdl -l 2 -r TRRA00002

vita3k-mono-probe: runtime-vpk
	@source tools/env.sh && dotnet build smoke/mono-vita/BootProbe.csproj -c Release -v minimal
	python3 tools/stage-vita3k.py --probe
	bash tools/vita3k-virtual.sh run --frontend sdl -l 2 -r TRRA00002

fetch-reference:
	bash tools/fetch-reference.sh

fetch-toolchain:
	bash tools/fetch-reference-toolchain.sh

fetch-firmware:
	bash tools/fetch-firmware.sh

install-firmware:
	bash tools/fetch-firmware.sh --install

install-virtual:
	bash tools/install-virtual.sh

vita3k:
	bash tools/run-vita3k.sh $(ARGS)

vita3k-virtual:
	bash tools/vita3k-virtual.sh start

vita3k-stop:
	bash tools/vita3k-virtual.sh stop

vita3k-screenshot:
	bash tools/vita3k-virtual.sh screenshot

clean-gxm:
	rm -rf smoke/gxm-vita/build work/gxm-native work/gxm-effects

clean: clean-gxm
	rm -rf smoke/hello-vita/build work/build
