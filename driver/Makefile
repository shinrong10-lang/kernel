KDIR             ?= /opt/ddk/kdir/android14-6.1
PWD              := $(shell pwd)
BYTE_HIDE_MODULE ?= 0
BYTE_SILENT_LOG  ?= 0

.PHONY: all stealth clean

all:
	$(MAKE) -C $(KDIR) M=$(PWD) ARCH=arm64 LLVM=1 \
		BYTE_HIDE_MODULE=$(BYTE_HIDE_MODULE) \
		BYTE_SILENT_LOG=$(BYTE_SILENT_LOG) \
		modules

stealth:
	$(MAKE) -C $(KDIR) M=$(PWD) ARCH=arm64 LLVM=1 \
		BYTE_HIDE_MODULE=1 \
		BYTE_SILENT_LOG=1 \
		modules

clean:
	$(MAKE) -C $(KDIR) M=$(PWD) ARCH=arm64 LLVM=1 clean
