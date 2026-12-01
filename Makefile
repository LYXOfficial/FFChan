# FFChan GNU Makefile (Linux & Windows MSYS2 / Git Bash / MinGW)
# For native Windows Visual Studio Developer Command Prompt, use: nmake -f Makefile.win

BUILD_DIR  ?= build
DIST_DIR   ?= dist
BUILD_TYPE ?= MinSizeRel
LTO        ?= ON
OFFLINE    ?= 0
QT_DIR     ?=
CMAKE      ?= cmake

ifeq ($(OS),Windows_NT)
  IS_WINDOWS := 1
  EXE_EXT    := .exe
  JOBS       ?= $(NUMBER_OF_PROCESSORS)
  ifeq ($(JOBS),)
    JOBS := 4
  endif
else
  IS_WINDOWS := 0
  EXE_EXT    :=
  JOBS       ?= $(shell nproc 2>/dev/null || echo 4)
endif

BIN := $(BUILD_DIR)/src/FFChan$(EXE_EXT)

CMAKE_ARGS := -B $(BUILD_DIR) -DCMAKE_BUILD_TYPE=$(BUILD_TYPE) -DFFCHAN_ENABLE_LTO=$(LTO)

ifneq ($(shell command -v ninja 2>/dev/null),)
  CMAKE_ARGS += -G Ninja
endif

ifneq ($(QT_DIR),)
  CMAKE_ARGS += -DCMAKE_PREFIX_PATH="$(QT_DIR)"
endif

ifeq ($(OFFLINE),1)
  CMAKE_ARGS += -DFETCHCONTENT_UPDATES_DISCONNECTED=ON
endif

.PHONY: all configure build release debug run package clean distclean help

all: build

help:
	@echo "FFChan Build Targets (GNU Make)"
	@echo ""
	@echo "  make              Configure & build ($(BUILD_TYPE), LTO=$(LTO))"
	@echo "  make release      Build with Release optimization"
	@echo "  make debug        Build with Debug symbols (LTO=OFF)"
	@echo "  make run          Build and launch FFChan"
	@echo "  make package      Assemble portable bundle in $(DIST_DIR)/"
	@echo "  make clean        Remove compiled targets (keeps _deps cache)"
	@echo "  make distclean    Remove $(BUILD_DIR)/ and $(DIST_DIR)/ completely"
	@echo ""
	@echo "Options:"
	@echo "  BUILD_TYPE=MinSizeRel|Release|Debug   (default: MinSizeRel)"
	@echo "  LTO=ON|OFF                            (default: ON)"
	@echo "  OFFLINE=1                             Skip FetchContent git updates"
	@echo "  QT_DIR=/path/to/Qt/6.x/gcc_64         Custom Qt6 prefix path"
	@echo "  JOBS=N                                Parallel build jobs (default: $(JOBS))"

configure:
	$(CMAKE) $(CMAKE_ARGS)

build: configure
	$(CMAKE) --build $(BUILD_DIR) --parallel $(JOBS)

release:
	$(MAKE) build BUILD_TYPE=Release

debug:
	$(MAKE) build BUILD_TYPE=Debug LTO=OFF

run: build
	$(BIN)

package: build
ifeq ($(IS_WINDOWS),1)
	@mkdir -p $(DIST_DIR)/FFChan-Windows
	@cp $(BIN) $(DIST_DIR)/FFChan-Windows/FFChan.exe
	@[ -f LICENSE.md ] && cp LICENSE.md $(DIST_DIR)/FFChan-Windows/ || true
	@windeployqt --qmldir qml --release --no-translations --no-compiler-runtime \
	  --no-system-d3d-compiler --no-opengl-sw $(DIST_DIR)/FFChan-Windows/FFChan.exe
	@rm -rf \
	  $(DIST_DIR)/FFChan-Windows/qml/QtQuick/Controls/FluentWinUI3 \
	  $(DIST_DIR)/FFChan-Windows/qml/QtQuick/Controls/Imagine \
	  $(DIST_DIR)/FFChan-Windows/qml/QtQuick/Controls/Material \
	  $(DIST_DIR)/FFChan-Windows/qml/QtQuick/Controls/Universal \
	  $(DIST_DIR)/FFChan-Windows/qml/QtQuick/Controls/Fusion \
	  $(DIST_DIR)/FFChan-Windows/qml/QtQuick/Controls/Windows \
	  $(DIST_DIR)/FFChan-Windows/qml/QtQuick/Controls/macOS
	@echo "Packaged into $(DIST_DIR)/FFChan-Windows"
else
	@ARCH=$$(uname -m); \
	  case "$$ARCH" in x86_64) ARCH=x64;; aarch64) ARCH=arm64;; esac; \
	  OUT="$(DIST_DIR)/FFChan-Linux-$$ARCH"; \
	  mkdir -p "$$OUT"; \
	  cp $(BIN) "$$OUT/FFChan"; \
	  cp icon.png "$$OUT/ffchan.png"; \
	  cp packaging/ffchan.desktop "$$OUT/ffchan.desktop"; \
	  [ -f LICENSE.md ] && cp LICENSE.md "$$OUT/" || true; \
	  strip --strip-all "$$OUT/FFChan" 2>/dev/null || true; \
	  tar -C $(DIST_DIR) -czf "$(DIST_DIR)/FFChan-linux-$$ARCH.tar.gz" "FFChan-Linux-$$ARCH"; \
	  echo "Packaged: $(DIST_DIR)/FFChan-linux-$$ARCH.tar.gz"
endif

clean:
	@if [ -d "$(BUILD_DIR)" ]; then $(CMAKE) --build $(BUILD_DIR) --target clean; fi

distclean:
	rm -rf $(BUILD_DIR) $(DIST_DIR)
