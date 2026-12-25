# Blacksmith Direct3D 8 Patron (Clean-Slate C++20 SDK Rebuild, v0.3.0.2)
# Builds strictly against an installed Blacksmith SDK (zero Blacksmith repo access).

BLACKSMITH_SDK      ?= $(HOME)/Library/Application Support/Blacksmith/SDK
PATRONS_INSTALL_DIR ?= $(HOME)/Library/Application Support/Blacksmith/Patrons
DESTDIR             ?=
RELEASE_DIR         ?= $(abspath $(CURDIR)/../..)/Release Build
_BS_SP              := $(subst ,, )
include $(subst $(_BS_SP),\$(_BS_SP),$(BLACKSMITH_SDK))/share/blacksmith-sdk.mk

PATRON_NAME     := d3d8
PATRON_TITLE    := Blacksmith Direct3D 8 Patron
PATRON_VERSION  := 0.3.0.2
PATRON_PROVIDES := driver.d3d8,guest.rpc.d3d8
BUILD           := build
OBJ             := $(BUILD)/obj
BUNDLE          := $(BUILD)/$(PATRON_NAME).patron
BUNDLE_BIN      := $(BUNDLE)/Contents/MacOS/$(PATRON_NAME)

HOST_CXX_SRCS := src/p_d3d8_caps.cpp src/p_d3d8_convert.cpp src/p_d3d8_device.cpp \
                 src/p_d3d8_resources.cpp src/p_d3d8_resources_io.cpp \
                 src/p_d3d8_shaders.cpp src/p_d3d8_shaders_resolve.cpp \
                 src/p_d3d8_state.cpp src/p_d3d8_state_sb.cpp src/p_d3d8_state_pack.cpp \
                 src/p_d3d8_draw_cache.cpp src/p_d3d8_draw.cpp src/p_d3d8_patch.cpp \
                 src/p_d3d8_rpc.cpp src/p_d3d8_patron.cpp
KIT_CXX_SRCS  := kit_d3d8/p_d3d8_kit_vdecl.cpp kit_d3d8/p_d3d8_kit_util.cpp \
                 kit_d3d8/p_d3d8_kit_vs11.cpp kit_d3d8/p_d3d8_kit_ps1x.cpp \
                 kit_d3d8/p_d3d8_kit_ps1x_tex.cpp kit_d3d8/p_d3d8_kit_ffp_vs.cpp \
                 kit_d3d8/p_d3d8_kit_ffp_fs.cpp kit_d3d8/p_d3d8_kit.cpp
HOST_OBJS     := $(patsubst src/%.cpp,$(OBJ)/%.o,$(HOST_CXX_SRCS)) \
                 $(patsubst kit_d3d8/%.cpp,$(OBJ)/%.o,$(KIT_CXX_SRCS))
ENTRY_OBJ     := $(OBJ)/p_entry_$(PATRON_NAME).o
HOST_CXXFLAGS := $(BS_PATRON_CXXFLAGS) -fno-exceptions -fno-rtti -fno-threadsafe-statics -Iinclude -Isrc -Ikit_d3d8

PE_DIR        := wine/d3d8_pe
PE_CXX_SRCS   := $(PE_DIR)/d3d8_pe_bridge.cpp $(PE_DIR)/d3d8_pe_conv.cpp \
                 $(PE_DIR)/d3d8_pe_resource_base.cpp $(PE_DIR)/d3d8_pe_buffers.cpp \
                 $(PE_DIR)/d3d8_pe_surface.cpp $(PE_DIR)/d3d8_pe_textures.cpp \
                 $(PE_DIR)/d3d8_pe_volume.cpp $(PE_DIR)/d3d8_pe_swapchain.cpp \
                 $(PE_DIR)/d3d8_pe_device.cpp $(PE_DIR)/d3d8_pe_device_res.cpp \
                 $(PE_DIR)/d3d8_pe_device_shader.cpp $(PE_DIR)/d3d8_pe_device_draw.cpp \
                 $(PE_DIR)/d3d8_pe_device_state.cpp \
                 $(PE_DIR)/d3d8_pe_d3d.cpp $(PE_DIR)/d3d8_pe_exports.cpp
PE_I386_CXX   := $(subst i686-w64-mingw32-gcc,i686-w64-mingw32-g++,$(BS_PE_I386_CC))
PE_CXXFLAGS   := -O2 -std=c++20 -fno-exceptions -fno-rtti -fno-threadsafe-statics -fno-builtin \
                 -Wall -Wextra -Werror -I"$(BS_SDK_WINE_INCDIR)" -I"$(BS_SDK_INCDIR)" -Iinclude -I$(PE_DIR)
PE_I386_OBJS  := $(OBJ)/pe_i386_bs_wine_bridge.o $(OBJ)/pe_i386_bs_wine_display.o \
                 $(patsubst $(PE_DIR)/%.cpp,$(OBJ)/pe_i386_%.o,$(PE_CXX_SRCS))
WINE_I386_DLL := $(BUILD)/wine/i386/d3d8.dll
WINE_I386_IMP := $(BUILD)/wine/i386/libd3d8.dll.a
WINE_PE_DLLS  := $(if $(BS_PE_I386_CC),$(WINE_I386_DLL))

.PHONY: all wine-pe audit test install release clean

all: $(BUNDLE_BIN)
wine-pe: $(WINE_PE_DLLS)

$(BUILD) $(OBJ):
	@mkdir -p $@

$(OBJ)/%.o: src/%.cpp | $(OBJ)
	$(BS_CXX) $(HOST_CXXFLAGS) -MMD -MP -c $< -o $@

$(OBJ)/%.o: kit_d3d8/%.cpp | $(OBJ)
	$(BS_CXX) $(HOST_CXXFLAGS) -MMD -MP -c $< -o $@

$(ENTRY_OBJ): $(BS_SDK_ENTRY_C_MK) | $(OBJ)
	$(BS_CC) $(BS_PATRON_CFLAGS) -DBS_PATRON_ENTRY_FN=p_$(PATRON_NAME)_get_contract_v1 \
		-DBS_PATRON_META_STEM='"$(PATRON_NAME)"' -DBS_PATRON_META_TITLE='"$(PATRON_TITLE)"' -c "$<" -o $@

$(OBJ)/pe_i386_bs_wine_bridge.o: $(BS_SDK_WINE_BRIDGE_C_MK) | $(OBJ)
	"$(BS_PE_I386_CC)" $(BS_PE_CFLAGS) -c "$<" -o $@

$(OBJ)/pe_i386_bs_wine_display.o: $(BS_SDK_WINE_DISPLAY_C_MK) | $(OBJ)
	"$(BS_PE_I386_CC)" $(BS_PE_CFLAGS) -c "$<" -o $@

$(OBJ)/pe_i386_%.o: $(PE_DIR)/%.cpp | $(OBJ)
	"$(PE_I386_CXX)" $(PE_CXXFLAGS) -MMD -MP -c $< -o $@

$(WINE_I386_DLL) $(WINE_I386_IMP): $(PE_I386_OBJS) $(PE_DIR)/d3d8.def | $(BUILD)
	@mkdir -p $(dir $@)
	"$(BS_PE_I386_CC)" $(BS_PE_I386_LDFLAGS) -Wl,--out-implib,$(WINE_I386_IMP) $(PE_I386_OBJS) $(PE_DIR)/d3d8.def -o $(WINE_I386_DLL)

$(BUNDLE_BIN): $(HOST_OBJS) $(ENTRY_OBJ) $(BS_SDK_HOST_LIB_MK) $(WINE_PE_DLLS) wine/d3d8_wine_manifest.conf | $(BUILD)
	$(BS_CC) $(BS_PATRON_LDFLAGS) -o $(OBJ)/$(PATRON_NAME).bin $(HOST_OBJS) $(ENTRY_OBJ) "$(BS_SDK_HOST_LIB)"
	"$(BS_SDK_PACK)" --name "$(PATRON_NAME)" --bin "$(OBJ)/$(PATRON_NAME).bin" --out "$(BUNDLE)" \
		--title "$(PATRON_TITLE)" --version "$(PATRON_VERSION)" --min-sdk "$(BS_PATRON_MIN_SDK)" \
		--provides "$(PATRON_PROVIDES)" \
		$(if $(WINE_PE_DLLS),--wine-dir "$(BUILD)/wine" --wine-conf wine/d3d8_wine_manifest.conf)
	@rm -f "$(OBJ)/$(PATRON_NAME).bin"

audit: all
	@$(BS_CC) -arch arm64 -std=c23 -Wall -Wextra -Werror -fsyntax-only -Iinclude -I"$(BS_SDK_INCDIR)" -x c include/p_d3d8_wire.h
	@$(BS_CC) -arch arm64 -std=c23 -Wall -Wextra -Werror -fsyntax-only -Iinclude -I"$(BS_SDK_INCDIR)" -x c include/p_d3d8_contract.h
	@python3 scripts/audit_d3d8.py

test: audit
	@python3 scripts/test_audit_d3d8.py
	@mkdir -p $(BUILD)/tests
	$(BS_CC) $(BS_HOST_CFLAGS) -Iinclude tests/test_p_d3d8_kind2_host.c $(BS_HOST_LDFLAGS) -o $(BUILD)/tests/test_p_d3d8_kind2_host
	MTL_DEBUG_LAYER=1 BS_CORE_STRICT=1 $(BUILD)/tests/test_p_d3d8_kind2_host $(BUNDLE)
	$(BS_CC) $(BS_HOST_CFLAGS) -Iinclude tests/test_p_d3d8_kind3_gpu.c $(BS_HOST_LDFLAGS) -o $(BUILD)/tests/test_p_d3d8_kind3_gpu
	MTL_DEBUG_LAYER=1 BS_CORE_STRICT=1 $(BUILD)/tests/test_p_d3d8_kind3_gpu $(BUNDLE)
	$(BS_CC) $(BS_HOST_CFLAGS) -Iinclude tests/test_p_d3d8_kind4_gpu.c $(BS_HOST_LDFLAGS) -o $(BUILD)/tests/test_p_d3d8_kind4_gpu
	MTL_DEBUG_LAYER=1 BS_CORE_STRICT=1 $(BUILD)/tests/test_p_d3d8_kind4_gpu $(BUNDLE)
	$(BS_CC) $(BS_HOST_CFLAGS) -Iinclude tests/test_p_d3d8_kind5_gpu.c $(BS_HOST_LDFLAGS) -o $(BUILD)/tests/test_p_d3d8_kind5_gpu
	MTL_DEBUG_LAYER=1 BS_CORE_STRICT=1 $(BUILD)/tests/test_p_d3d8_kind5_gpu $(BUNDLE)
	$(BS_CC) $(BS_HOST_CFLAGS) -Iinclude tests/test_p_d3d8_kind6_gpu.c $(BS_HOST_LDFLAGS) -o $(BUILD)/tests/test_p_d3d8_kind6_gpu
	MTL_DEBUG_LAYER=1 BS_CORE_STRICT=1 $(BUILD)/tests/test_p_d3d8_kind6_gpu $(BUNDLE)
	$(BS_CC) $(BS_HOST_CFLAGS) -Iinclude tests/test_p_d3d8_kind6_gfx_gpu.c $(BS_HOST_LDFLAGS) -o $(BUILD)/tests/test_p_d3d8_kind6_gfx_gpu
	MTL_DEBUG_LAYER=1 BS_CORE_STRICT=1 $(BUILD)/tests/test_p_d3d8_kind6_gfx_gpu $(BUNDLE)
	@if [ -n "$(BS_PE_I386_CC)" ]; then \
	  "$(BS_PE_I386_CC)" -O2 -std=c23 -Wall -Wextra -Werror -Wl,--enable-stdcall-fixup tests/win32/test_d3d8_pe_kind2.c $(WINE_I386_IMP) -o $(BUILD)/tests/test_d3d8_pe_kind2_i386.exe && \
	  test -s $(BUILD)/tests/test_d3d8_pe_kind2_i386.exe && \
	  echo "[PASS] test_d3d8_pe_kind2_i386.exe compiled & linked cleanly against libd3d8.dll.a"; \
	fi

install: audit
	@mkdir -p "$(DESTDIR)$(PATRONS_INSTALL_DIR)"
	@rm -rf "$(DESTDIR)$(PATRONS_INSTALL_DIR)/$(PATRON_NAME).patron"
	@cp -R "$(BUNDLE)" "$(DESTDIR)$(PATRONS_INSTALL_DIR)/$(PATRON_NAME).patron"

release: audit
	@mkdir -p "$(RELEASE_DIR)/Patrons" "$(BUILD)/release"
	@rm -rf "$(RELEASE_DIR)/Patrons/$(PATRON_NAME).patron" "$(BUILD)/release/$(PATRON_NAME).patron.zip" "$(BUILD)/release/blacksmith-source.json"
	@cp -R "$(BUNDLE)" "$(RELEASE_DIR)/Patrons/"
	@/usr/bin/ditto -c -k --keepParent "$(BUNDLE)" "$(BUILD)/release/$(PATRON_NAME).patron.zip"
	@python3 "$(BS_SDK_SOURCE_AUDIT)" --stamp-release --source blacksmith-source.json \
		--out "$(BUILD)/release/blacksmith-source.json" --tag "v$(PATRON_VERSION)" \
		--version "$(PATRON_VERSION)" --asset "patron=$(BUILD)/release/$(PATRON_NAME).patron.zip"

clean:
	@rm -rf $(BUILD)

-include $(HOST_OBJS:.o=.d) $(PE_I386_OBJS:.o=.d)
