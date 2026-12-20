# Blacksmith Direct3D 8 Patron (Clean-Slate SDK Rebuild, v0.3.0.0)
# Builds strictly against an installed Blacksmith SDK (zero Blacksmith repo access).

BLACKSMITH_SDK ?= $(HOME)/Library/Application Support/Blacksmith/SDK
_BS_SP         := $(subst ,, )
include $(subst $(_BS_SP),\$(_BS_SP),$(BLACKSMITH_SDK))/share/blacksmith-sdk.mk

PATRON_VERSION := 0.3.0.0
BUILD          := build

.PHONY: all audit test clean

all: audit

audit:
	@python3 scripts/audit_d3d8.py

test: audit
	@python3 scripts/test_audit_d3d8.py

clean:
	@rm -rf $(BUILD)
