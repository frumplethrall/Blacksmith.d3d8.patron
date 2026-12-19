# Standalone Blacksmith Patron: d3d8.patron (Direct3D 8 over Temper, Forge, Anvil, Smelter & Core)
# Builds strictly against an installed Blacksmith SDK (zero Blacksmith repo access).

BLACKSMITH_SDK      ?= $(HOME)/Library/Application Support/Blacksmith/SDK
PATRONS_INSTALL_DIR ?= $(HOME)/Library/Application Support/Blacksmith/Patrons
DESTDIR             ?=
RELEASE_DIR         ?= $(abspath $(CURDIR)/../..)/Release Build

_BS_SP              := $(subst ,, )
include $(subst $(_BS_SP),\$(_BS_SP),$(BLACKSMITH_SDK))/share/blacksmith-sdk.mk

PATRON_NAME     := d3d8
PATRON_TITLE    := Blacksmith Direct3D 8 Patron
PATRON_VERSION  := 0.1.0.0
PATRON_PROVIDES := driver.d3d8,guest.rpc.d3d8
PATRON_REQUIRES :=

BUILD      := build
OBJ        := $(BUILD)/obj
GEN        := $(BUILD)/gen
BUNDLE     := $(BUILD)/$(PATRON_NAME).patron
BUNDLE_BIN := $(BUNDLE)/Contents/MacOS/$(PATRON_NAME)

C_SRCS := \
	src/p_d3d8_core.c \
	src/p_d3d8_caps.c \
	src/p_d3d8_res.c \
	src/p_d3d8_shader.c \
	src/p_d3d8_pipe.c \
	src/p_d3d8_bind.c \
	src/p_d3d8_state.c \
	src/p_d3d8_tess.c \
	src/p_d3d8_draw.c \
	src/p_d3d8_rpc.c

WINE_GEN_PE_C     := $(GEN)/d3d8_wine_pe.c
WINE_GEN_PE_DEF   := $(GEN)/d3d8_wine_pe.def
WINE_GEN_HOST_H   := $(GEN)/d3d8_wine_host.h
WINE_GEN_HOST_C   := $(GEN)/d3d8_wine_host.c
WINE_GEN_MANIFEST := $(GEN)/d3d8_wine_manifest.conf
WINE_GEN_ALL      := $(WINE_GEN_PE_C) $(WINE_GEN_PE_DEF) $(WINE_GEN_HOST_H) $(WINE_GEN_HOST_C) $(WINE_GEN_MANIFEST)

WINE_PE_DIR       := wine/d3d8_pe
WINE_PE_SRCS      := $(WINE_PE_DIR)/d3d8_pe_exports.c \
                     $(WINE_PE_DIR)/d3d8_pe_d3d.c \
                     $(WINE_PE_DIR)/d3d8_pe_res.c \
                     $(WINE_PE_DIR)/d3d8_pe_device.c
WINE_PE_DEF       := $(WINE_PE_DIR)/d3d8.def
WINE_PE_I386_OBJS := $(OBJ)/pe_i386_d3d8_wine_pe.o $(OBJ)/pe_i386_bs_wine_bridge.o \
                     $(patsubst $(WINE_PE_DIR)/%.c,$(OBJ)/pe_i386_%.o,$(WINE_PE_SRCS))
WINE_I386_DLL     := $(BUILD)/wine/i386/d3d8.dll
WINE_I386_IMP     := $(BUILD)/wine/i386/libd3d8.dll.a
WINE_PE_DLLS      := $(if $(BS_PE_I386_CC),$(WINE_I386_DLL))

METAL      ?= xcrun -sdk macosx metal
METALLIB   ?= xcrun -sdk macosx metallib
METALFLAGS := -std=metal3.2 -Wall -Wextra -Werror -Isrc

KIT_CPP_SRCS := \
	kit_d3d8/src/p_d3d8_kit_util.cpp \
	kit_d3d8/src/p_d3d8_kit_shader.cpp
KIT_OBJS := $(patsubst kit_d3d8/src/%.cpp,$(OBJ)/kitd3d8_%.o,$(KIT_CPP_SRCS))
LIB_KIT  := $(BUILD)/libp_d3d8_kit_shader.a

AIR_OBJ    := $(OBJ)/p_d3d8_ffp_air.o
OBJS       := $(patsubst src/%.c,$(OBJ)/%.o,$(C_SRCS)) $(OBJ)/d3d8_wine_host.o $(AIR_OBJ)
ENTRY_OBJ  := $(OBJ)/p_entry_$(PATRON_NAME).o
KIT_INC    := -Ikit_d3d8 -Ikit_d3d8/src -Isrc
LOCAL_INC  := -Iinclude -Isrc -Ikit_d3d8 -I$(GEN)

.PHONY: all wine-pe audit test install release clean

all: $(BUNDLE_BIN)

$(OBJ) $(GEN) $(BUILD):
	@mkdir -p $@

$(GEN)/p_d3d8_ffp.air: shaders/p_d3d8_ffp.metal src/p_d3d8_shader_abi.h | $(GEN)
	$(METAL) $(METALFLAGS) -c $< -o $@

$(GEN)/p_d3d8_ffp.metallib: $(GEN)/p_d3d8_ffp.air | $(GEN)
	$(METALLIB) $< -o $@

$(GEN)/p_d3d8_ffp_air.c: $(GEN)/p_d3d8_ffp.metallib tools/metal_to_c.py | $(GEN)
	python3 tools/metal_to_c.py $< $@ p_d3d8_ffp_air

$(WINE_GEN_ALL): wine_bridge.conf | $(GEN)
	"$(BS_SDK_WINEGEN)" wine_bridge.conf --out-dir $(GEN)

$(OBJ)/kitd3d8_%.o: kit_d3d8/src/%.cpp kit_d3d8/p_d3d8_kit_shader.h kit_d3d8/src/p_d3d8_kit_internal.hpp | $(OBJ)
	$(BS_CXX) $(BS_PATRON_CXXFLAGS) $(KIT_INC) -MMD -MP -c $< -o $@

$(LIB_KIT): $(KIT_OBJS) | $(BUILD)
	rm -f $@ && ar rcs $@ $^

$(AIR_OBJ): $(GEN)/p_d3d8_ffp_air.c | $(OBJ)
	$(BS_CC) $(BS_PATRON_CFLAGS) -c $< -o $@

$(OBJ)/%.o: src/%.c $(WINE_GEN_HOST_H) | $(OBJ)
	$(BS_CC) $(BS_PATRON_CFLAGS) $(LOCAL_INC) -DP_PATRON_VERSION_STR='"$(PATRON_VERSION)"' -MMD -MP -c $< -o $@

$(OBJ)/d3d8_wine_host.o: $(WINE_GEN_HOST_C) $(WINE_GEN_HOST_H) | $(OBJ)
	$(BS_CC) $(BS_PATRON_CFLAGS) $(LOCAL_INC) -c $< -o $@

$(GEN)/d3d8_wine_pe_int.c: $(WINE_GEN_PE_C) | $(GEN)
	@sed 's/__declspec(dllexport)//g' $< > $@

$(OBJ)/pe_i386_d3d8_wine_pe.o: $(GEN)/d3d8_wine_pe_int.c include/p_d3d8_rpc_pe.h | $(OBJ)
	"$(BS_PE_I386_CC)" $(BS_PE_CFLAGS) -include include/p_d3d8_rpc_pe.h -c $< -o $@

$(OBJ)/pe_i386_bs_wine_bridge.o: $(BS_SDK_WINE_BRIDGE_C_MK) | $(OBJ)
	"$(BS_PE_I386_CC)" $(BS_PE_CFLAGS) -c "$<" -o $@

$(OBJ)/pe_i386_%.o: $(WINE_PE_DIR)/%.c $(WINE_PE_DIR)/d3d8_pe_internal.h include/p_d3d8_rpc_pe.h include/p_d3d8_types.h | $(OBJ)
	"$(BS_PE_I386_CC)" $(BS_PE_CFLAGS) -Iinclude -I$(WINE_PE_DIR) -c $< -o $@

$(WINE_I386_DLL) $(WINE_I386_IMP): $(WINE_PE_I386_OBJS) $(WINE_PE_DEF) | $(BUILD)
	@mkdir -p $(dir $@)
	"$(BS_PE_I386_CC)" $(BS_PE_I386_LDFLAGS) -Wl,--out-implib,$(WINE_I386_IMP) $(WINE_PE_I386_OBJS) $(WINE_PE_DEF) -o $(WINE_I386_DLL)

wine-pe: $(WINE_PE_DLLS)

$(ENTRY_OBJ): $(BS_SDK_ENTRY_C_MK) | $(OBJ)
	$(BS_CC) $(BS_PATRON_CFLAGS) -DBS_PATRON_ENTRY_FN=p_$(PATRON_NAME)_get_contract_v1 \
		-DBS_PATRON_META_STEM='"$(PATRON_NAME)"' -DBS_PATRON_META_TITLE='"$(PATRON_TITLE)"' \
		-c "$<" -o $@

$(BUNDLE_BIN): $(OBJS) $(ENTRY_OBJ) $(LIB_KIT) $(BS_SDK_HOST_LIB_MK) $(WINE_PE_DLLS) $(WINE_GEN_MANIFEST) | $(BUILD)
	$(BS_CXX) $(BS_PATRON_LDFLAGS) -o $(OBJ)/$(PATRON_NAME).bin $(OBJS) $(ENTRY_OBJ) $(LIB_KIT) "$(BS_SDK_HOST_LIB)"
	"$(BS_SDK_PACK)" --name "$(PATRON_NAME)" --bin "$(OBJ)/$(PATRON_NAME).bin" --out "$(BUNDLE)" \
		--title "$(PATRON_TITLE)" --version "$(PATRON_VERSION)" \
		--min-sdk "$(BS_SDK_VERSION)" \
		--provides "$(PATRON_PROVIDES)" \
		$(if $(WINE_PE_DLLS),--wine-dir "$(BUILD)/wine" --wine-conf "$(WINE_GEN_MANIFEST)")
	@rm -f "$(OBJ)/$(PATRON_NAME).bin"

audit: all
	@test -f $(BUNDLE_BIN) || { echo "[FAIL] missing $(BUNDLE_BIN)"; exit 1; }
	@test -f $(BUNDLE)/Contents/Info.plist || { echo "[FAIL] missing Info.plist"; exit 1; }
	@test -f $(BUNDLE)/Contents/Resources/manifest.conf || { echo "[FAIL] missing manifest.conf"; exit 1; }
	@grep -qx 'version = $(PATRON_VERSION)' $(BUNDLE)/Contents/Resources/manifest.conf || { echo "[FAIL] manifest version != $(PATRON_VERSION)"; exit 1; }
	@grep -qx 'min_sdk_version = $(BS_SDK_VERSION)' $(BUNDLE)/Contents/Resources/manifest.conf || { echo "[FAIL] manifest min_sdk_version != $(BS_SDK_VERSION)"; exit 1; }
	@[ "$$(plutil -extract BSFullVersion raw $(BUNDLE)/Contents/Info.plist 2>/dev/null)" = "$(PATRON_VERSION)" ] || { echo "[FAIL] Info.plist BSFullVersion != $(PATRON_VERSION)"; exit 1; }
	@bad_res=$$(find $(BUNDLE)/Contents/Resources -name '*.dylib' -o -name '*.so' || true); \
	  [ -z "$$bad_res" ] || { echo "[FAIL] TN2206 violation: Mach-O binary in Contents/Resources: $$bad_res"; exit 1; }
	@otool -hv $(BUNDLE_BIN) | grep -q 'BUNDLE' || { echo "[FAIL] $(BUNDLE_BIN) is not MH_BUNDLE"; exit 1; }
	@exp=$$(nm -gU $(BUNDLE_BIN) | awk '{print $$3}' | sort); \
	  [ "$$exp" = "_bs_forge_plugin_get_abi_v1" ] || { echo "[FAIL] bad exports: $$exp"; exit 1; }
	@bad_fw=$$(otool -L $(BUNDLE_BIN) | tail -n +2 | grep -E '/System/Library/Frameworks/' || true); \
	  [ -z "$$bad_fw" ] || { echo "[FAIL] forbidden Apple framework: $$bad_fw"; exit 1; }
	@bad_dep=$$(otool -L $(BUNDLE_BIN) | tail -n +2 | grep -vE '^[[:space:]]*(/usr/lib/|@rpath/|@loader_path/)' || true); \
	  [ -z "$$bad_dep" ] || { echo "[FAIL] unexpected dylib dep: $$bad_dep"; exit 1; }
	@otool -L $(BUNDLE_BIN) | tail -n +2 | awk '{print $$1}' | grep -qx '@rpath/blacksmith.bsmith' || { echo "[FAIL] missing @rpath/blacksmith.bsmith dep"; exit 1; }
	@bad_dylib=$$(otool -L $(BUNDLE_BIN) | tail -n +2 | awk '{print $$1}' | grep '\.dylib$$' | grep -vE '^(/System/|/usr/lib/)' || true); \
	  [ -z "$$bad_dylib" ] || { echo "[FAIL] legacy non-system .dylib dep (must use .bsmith): $$bad_dylib"; exit 1; }
	@if nm -u $(BUNDLE_BIN) | grep -E '_bs_(core|host|ingress|window|surface_window|anvil|tongs|cast|smelter)_|_core_(sync|resource|shader|cmd|polish|display)_'; then \
	  echo "[FAIL] forbidden direct Blacksmith internal symbol import!"; exit 1; \
	fi
	@if nm -m $(OBJS) $(KIT_OBJS) $(ENTRY_OBJ) | grep -E '__DATA,__(data|bss|common)' | grep -v '__DATA,__const' | grep -v 'non-external ltmp'; then \
	  echo "[FAIL] Rule-6 mutable global detected!"; exit 1; \
	fi
	@if nm -u $(OBJS) $(KIT_OBJS) | grep -E '[[:space:]]_(getenv|malloc|calloc|realloc|free|memcpy|memmove|memset|memcmp|pthread_mutex_|os_unfair_lock_)'; then \
	  echo "[FAIL] forbidden raw libc/OS symbol (use Bellows & bs_forge_env)!"; exit 1; \
	fi
	@if grep -qE '^[[:space:]]*static[[:space:]]+inline\b' include/p_d3d8_types.h include/p_d3d8_contract.h include/p_d3d8_rpc_pe.h src/p_d3d8_bind.h kit_d3d8/p_d3d8_kit_shader.h $(WINE_GEN_HOST_H) $(WINE_PE_DIR)/d3d8_pe_internal.h; then \
	  echo "[FAIL] static inline forbidden in pure-C23 public/generated/PE headers"; exit 1; \
	fi
	@$(BS_CC) -arch arm64 -std=c23 -Wall -Wextra -Werror -fsyntax-only -Iinclude -I"$(BS_SDK_INCDIR)" -x c include/p_d3d8_types.h || { echo "[FAIL] include/p_d3d8_types.h standalone C23 check failed"; exit 1; }
	@$(BS_CC) -arch arm64 -std=c23 -Wall -Wextra -Werror -fsyntax-only -Iinclude -I"$(BS_SDK_INCDIR)" -x c include/p_d3d8_contract.h || { echo "[FAIL] include/p_d3d8_contract.h standalone C23 check failed"; exit 1; }
	@$(BS_CC) -arch arm64 -std=c23 -Wall -Wextra -Werror -fsyntax-only -Iinclude -I"$(BS_SDK_INCDIR)" -x c include/p_d3d8_rpc_pe.h || { echo "[FAIL] include/p_d3d8_rpc_pe.h standalone C23 check failed"; exit 1; }
	@$(BS_CC) -arch arm64 -std=c23 -Wall -Wextra -Werror -fsyntax-only -Isrc -I"$(BS_SDK_INCDIR)" -x c src/p_d3d8_bind.h || { echo "[FAIL] src/p_d3d8_bind.h standalone C23 check failed"; exit 1; }
	@$(BS_CC) -arch arm64 -std=c23 -Wall -Wextra -Werror -fsyntax-only -Ikit_d3d8 -I"$(BS_SDK_INCDIR)" -x c kit_d3d8/p_d3d8_kit_shader.h || { echo "[FAIL] kit_d3d8/p_d3d8_kit_shader.h standalone C23 check failed"; exit 1; }
	@$(BS_CC) -arch arm64 -std=c23 -Wall -Wextra -Werror -fsyntax-only -I$(GEN) -I"$(BS_SDK_INCDIR)" -x c $(WINE_GEN_HOST_H) || { echo "[FAIL] $(WINE_GEN_HOST_H) standalone C23 check failed"; exit 1; }
	@if grep -rnE '#include[[:space:]]*<metal_|MTL4LibraryDescriptor|newLibraryWithSource' include/ src/ $(WINE_PE_DIR)/; then \
	  echo "[FAIL] forbidden runtime MSL / Metal header inside C sources"; exit 1; \
	fi
	@if grep -rnE 'D3D8_RING_|ring_buf|ring_alloc[[:space:]]*\(|ring_cap|ring_off|dummy_buf' src/; then \
	  echo "[FAIL] forbidden hand-rolled ring/dummy buffer (must use Tongs p_d3d8_bind)"; exit 1; \
	fi
	@head -c 4 $(GEN)/p_d3d8_ffp.metallib | grep -qx 'MTLB' || { echo "[FAIL] invalid MTLB magic on AOT shader bundle"; exit 1; }
	@grep -qE '^provides[[:space:]]*=.*driver\.d3d8' $(BUNDLE)/Contents/Resources/manifest.conf || { echo "[FAIL] manifest missing driver.d3d8"; exit 1; }
	@grep -qE '^provides[[:space:]]*=.*guest\.rpc\.d3d8' $(BUNDLE)/Contents/Resources/manifest.conf || { echo "[FAIL] manifest missing guest.rpc.d3d8"; exit 1; }
	@if [ -n "$(BS_PE_I386_CC)" ]; then \
	  dll="$(BUNDLE)/Contents/Resources/wine/i386/d3d8.dll"; \
	  test -s "$$dll" || { echo "[FAIL] missing bundled wine/i386/d3d8.dll"; exit 1; }; \
	  grep -qE '^wine_dlls[[:space:]]*=.*d3d8\.dll' $(BUNDLE)/Contents/Resources/manifest.conf || { echo "[FAIL] manifest missing wine_dlls = d3d8.dll"; exit 1; }; \
	  grep -qE '^wine_override[[:space:]]*=[[:space:]]*native' $(BUNDLE)/Contents/Resources/manifest.conf || { echo "[FAIL] manifest missing wine_override = native"; exit 1; }; \
	  pe_nm="$$(dirname "$(BS_PE_I386_CC)")/i686-w64-mingw32-nm"; \
	  pe_obj="$$(dirname "$(BS_PE_I386_CC)")/llvm-readobj"; \
	  if [ -x "$$pe_nm" ]; then \
	    bad_crt=$$("$$pe_nm" -u $(WINE_PE_I386_OBJS) | grep -E '\b_?(memcpy|memset|memmove|memcmp|malloc|calloc|realloc|free)\b' || true); \
	    [ -z "$$bad_crt" ] || { echo "[FAIL] forbidden i386 CRT memory/heap relocs: $$bad_crt"; exit 1; }; \
	  fi; \
	  if [ -x "$$pe_obj" ]; then \
	    "$$pe_obj" --file-headers "$$dll" | grep -q 'IMAGE_FILE_MACHINE_I386' || { echo "[FAIL] d3d8.dll is not IMAGE_FILE_MACHINE_I386"; exit 1; }; \
	    for sym in Direct3DCreate8 ValidateVertexShader ValidatePixelShader DebugSetMute; do \
	      "$$pe_obj" --coff-exports "$$dll" | grep -qE "Name:[[:space:]]*$$sym$$" || { echo "[FAIL] i386 d3d8.dll missing export $$sym"; exit 1; }; \
	    done; \
	    if "$$pe_obj" --coff-exports "$$dll" | grep -qE 'Name:[[:space:]]*D3d8Rpc'; then \
	      echo "[FAIL] internal D3d8Rpc* leaked into d3d8.dll exports!"; exit 1; \
	    fi; \
	    if "$$pe_obj" --coff-imports "$$dll" | grep -iq 'Name:[[:space:]]*user32\.dll'; then \
	      echo "[FAIL] i386 d3d8.dll must not statically import user32.dll"; exit 1; \
	    fi; \
	  fi; \
	fi
	@codesign --verify --deep --strict $(BUNDLE) || { echo "[FAIL] codesign verify failed"; exit 1; }
	@python3 "$(BS_SDK_SOURCE_AUDIT)" --check-source blacksmith-source.json --patron-manifest "$(BUNDLE)/Contents/Resources/manifest.conf"
	@echo "[PASS] $(PATRON_NAME).patron pure-C23 SDK audit clean (MH_BUNDLE + i386 wine/d3d8.dll, 1 export, 0 frameworks, 0 globals, 0 raw libc/OS, 0 CRT relocs, AOT MTLB OK, source manifest & deep codesign OK)"

$(OBJ)/test_d3d8_wine_pe.o: $(WINE_GEN_PE_C) include/p_d3d8_rpc_pe.h tests/pe_sim/bs_wine_patron_bridge.h | $(OBJ)
	$(BS_CC) $(BS_HOST_CFLAGS) -Itests/pe_sim -include include/p_d3d8_rpc_pe.h -c $(WINE_GEN_PE_C) -o $@

test: audit $(OBJ)/test_d3d8_wine_pe.o $(if $(BS_PE_I386_CC),$(WINE_I386_IMP))
	$(BS_CC) $(BS_HOST_CFLAGS) -Iinclude tests/test_p_d3d8_core_gpu.c $(BS_HOST_LDFLAGS) -o $(BUILD)/test_p_d3d8_core_gpu
	$(BS_CC) $(BS_HOST_CFLAGS) -Iinclude tests/test_p_d3d8_pipe_gpu.c $(BS_HOST_LDFLAGS) -o $(BUILD)/test_p_d3d8_pipe_gpu
	$(BS_CC) $(BS_HOST_CFLAGS) -Iinclude tests/test_p_d3d8_render_gpu.c $(BS_HOST_LDFLAGS) -o $(BUILD)/test_p_d3d8_render_gpu
	$(BS_CC) $(BS_HOST_CFLAGS) -Itests/pe_sim -Iinclude -I$(GEN) tests/test_p_d3d8_rpc_gpu.c tests/pe_sim/bs_wine_patron_sim.c $(OBJ)/test_d3d8_wine_pe.o $(BS_HOST_LDFLAGS) -o $(BUILD)/test_p_d3d8_rpc_gpu
	@if [ -n "$(BS_PE_I386_CC)" ]; then \
	  mkdir -p $(BUILD)/tests; \
	  "$(BS_PE_I386_CC)" -O2 -std=c23 -Wall -Wextra -Werror tests/win32/test_d3d8_pe_smoke.c $(WINE_I386_IMP) -o $(BUILD)/tests/test_d3d8_pe_smoke_i386.exe; \
	  echo "[PASS] test_d3d8_pe_smoke_i386.exe compiled & linked cleanly against d3d8.dll import lib"; \
	fi
	MTL_DEBUG_LAYER=1 BS_CORE_STRICT=1 $(BUILD)/test_p_d3d8_core_gpu
	MTL_DEBUG_LAYER=1 BS_CORE_STRICT=1 $(BUILD)/test_p_d3d8_pipe_gpu
	MTL_DEBUG_LAYER=1 BS_CORE_STRICT=1 $(BUILD)/test_p_d3d8_render_gpu
	MTL_DEBUG_LAYER=1 BS_CORE_STRICT=1 $(BUILD)/test_p_d3d8_rpc_gpu

install: audit
	@mkdir -p "$(DESTDIR)$(PATRONS_INSTALL_DIR)"
	@rm -rf "$(DESTDIR)$(PATRONS_INSTALL_DIR)/$(PATRON_NAME).patron"
	@cp -R "$(BUNDLE)" "$(DESTDIR)$(PATRONS_INSTALL_DIR)/$(PATRON_NAME).patron"

release: audit
	@mkdir -p "$(RELEASE_DIR)/Patrons" "$(BUILD)/release"
	@rm -rf "$(RELEASE_DIR)/Patrons/$(PATRON_NAME).patron" "$(BUILD)/release/$(PATRON_NAME).patron.zip" "$(BUILD)/release/blacksmith-source.json"
	@cp -R "$(BUNDLE)" "$(RELEASE_DIR)/Patrons/"
	@codesign --verify --deep --strict "$(RELEASE_DIR)/Patrons/$(PATRON_NAME).patron" || { echo "[FAIL] codesign verify failed on released $(PATRON_NAME).patron"; exit 1; }
	@/usr/bin/ditto -c -k --keepParent "$(BUNDLE)" "$(BUILD)/release/$(PATRON_NAME).patron.zip"
	@python3 "$(BS_SDK_SOURCE_AUDIT)" --stamp-release \
		--source blacksmith-source.json \
		--out "$(BUILD)/release/blacksmith-source.json" \
		--tag "v$(PATRON_VERSION)" \
		--version "$(PATRON_VERSION)" \
		--asset "patron=$(BUILD)/release/$(PATRON_NAME).patron.zip"
	@echo "[OK] Staged $(PATRON_NAME).patron release -> $(RELEASE_DIR)/Patrons/$(PATRON_NAME).patron & $(BUILD)/release/$(PATRON_NAME).patron.zip"

clean:
	@rm -rf $(BUILD)

-include $(OBJS:.o=.d) $(KIT_OBJS:.o=.d)
