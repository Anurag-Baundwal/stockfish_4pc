#
# Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
# Makefile
#

UNAME_S := $(shell uname -s)
ARCH    := $(shell uname -m)

# 1. Select Compiler per platform
ifeq ($(UNAME_S),Darwin)
    # macOS defaults to clang++
    CXX ?= clang++
else ifneq ($(TERMUX_VERSION),)
    # Android (Termux) defaults to clang++
    CXX ?= clang++
else
    # Windows (MSYS2 / MinGW) and regular Linux default to g++
    CXX ?= g++
endif

# 2. Select Architecture flags
ifeq ($(ARCH),aarch64)
    # Android (Termux) and ARM64 Linux. Use the dot product instructions when
    # this CPU has them, as -march=native does on x86: OpenBench builds the
    # engine on the machine that runs it.
    ifneq ($(shell grep -m1 -o asimddp /proc/cpuinfo 2>/dev/null),)
        ARCH_FLAGS = -march=armv8.2-a+dotprod
    else
        ARCH_FLAGS = -march=armv8-a
    endif
else ifeq ($(ARCH),arm64)
    # Apple Silicon (M1/M2/M3/M4) or ARM64 Linux
    ifeq ($(UNAME_S),Darwin)
        ARCH_FLAGS = -march=native
    else
        ARCH_FLAGS = -march=armv8-a
    endif
else
    # x86_64 (Windows / Intel Linux)
    ARCH_FLAGS = -march=native
endif

CXXFLAGS = -std=c++17 -O3 $(ARCH_FLAGS) -flto=auto -DUSE_PEXT -DNDEBUG -Wall -Wextra -MMD -MP $(EXTRACXXFLAGS)
LDFLAGS  = -O3 $(ARCH_FLAGS) -flto=auto $(EXTRALDFLAGS)

# Git/build info for versioning
BUILD_SHA_FILE       := .build_sha.txt
BUILD_DATE_FILE      := .build_date.txt
BUILD_DIFFINDEX_FILE := .build_diffindex.txt

GIT_SHA       := $(shell git rev-parse HEAD 2>/dev/null | cut -c 1-8 || true)
GIT_DATE      := $(shell git show -s --date=format:%Y%m%d --format=%cd HEAD 2>/dev/null || true)
GIT_DIFFINDEX := $(shell git update-index --refresh >/dev/null 2>&1; git -c core.filemode=false -c core.autocrlf=false diff-index --quiet HEAD -- 2>/dev/null; [ $$? -eq 1 ] && echo 1 || true)

define cache_file_contents
$(shell \
	if [ ! -f "$(1)" ] || [ "$$(cat "$(1)" 2>/dev/null)" != "$(2)" ]; then \
		printf '%s\n' "$(2)" > "$(1)"; \
	fi)
endef

ifeq ($(filter clean objclean profileclean,$(MAKECMDGOALS)),)
_ := $(call cache_file_contents,$(BUILD_SHA_FILE),$(GIT_SHA))
_ := $(call cache_file_contents,$(BUILD_DATE_FILE),$(GIT_DATE))
_ := $(call cache_file_contents,$(BUILD_DIFFINDEX_FILE),$(GIT_DIFFINDEX))
endif

ifeq ($(UNAME_S),Darwin)
    # macOS
    # Use the SDK selected by Xcode; the compiler's implicit SDK may differ.
    SDKROOT ?= $(shell xcrun --sdk macosx --show-sdk-path 2>/dev/null)
    export SDKROOT
    LDFLAGS += -pthread
    EXE ?= stockfish_4pc
else ifeq ($(UNAME_S),Linux)
    # Linux / WSL / Android (Termux)
    LDFLAGS += -pthread
    EXE ?= stockfish_4pc
else
    # Windows / MSYS2 / MinGW
    LDFLAGS += -static -static-libgcc -static-libstdc++ -lpthread
    LDFLAGS += -Wl,--stack,8388608
    EXE ?= stockfish_4pc.exe
endif

SRCS = benchmark.cpp bitboard.cpp engine.cpp main.cpp memory.cpp misc.cpp movegen.cpp movepick.cpp nnue/nnue_accumulator.cpp nnue/nnue_network.cpp position.cpp search.cpp thread.cpp timeman.cpp tools/opening_book.cpp tools/sfen_packer.cpp tools/training_data_generator.cpp tt.cpp tune.cpp uci.cpp ucioption.cpp
OBJS = $(SRCS:.cpp=.o)
DEPS = $(OBJS:.o=.d)

.PHONY: default all clean

# OpenBench builds the engine with a plain `make`. Datagen runs for days, so on
# this branch that makes a PGO build, and a plain one if PGO fails (clang
# without llvm-profdata, for example). `make all` builds without PGO.
default:
	$(MAKE) profile-build || { $(MAKE) objclean profileclean && $(MAKE) all; }

all: $(EXE)

$(EXE): $(OBJS)
	+$(CXX) -o $@ $(OBJS) $(LDFLAGS)

misc.o: misc.cpp $(BUILD_SHA_FILE) $(BUILD_DATE_FILE) $(BUILD_DIFFINDEX_FILE)
	$(CXX) $(CXXFLAGS) $(if $(GIT_SHA),-DGIT_SHA=$(GIT_SHA)) $(if $(GIT_DATE),-DGIT_DATE=$(GIT_DATE)) $(if $(GIT_DIFFINDEX),-DGIT_DIFFINDEX=$(GIT_DIFFINDEX)) -c $< -o $@

%.o: %.cpp
	$(CXX) $(CXXFLAGS) -c $< -o $@

-include $(DEPS)

# Profile-guided optimization (PGO)
.PHONY: profile-build objclean profileclean

# Detect whether the compiler is clang or gcc
IS_CLANG := $(shell $(CXX) -v 2>&1 | grep -q "clang" && echo 1 || echo 0)

ifeq ($(IS_CLANG),1)
    LLVM_PROFDATA ?= llvm-profdata
    PROFILE_MAKE  = clang-profile-make
    PROFILE_USE   = clang-profile-use
else
    PROFILE_MAKE  = gcc-profile-make
    PROFILE_USE   = gcc-profile-use
endif

# Xcode doesn't put llvm-profdata on the PATH
ifeq ($(UNAME_S),Darwin)
    XCRUN = xcrun
endif

profile-build: objclean profileclean
	@echo ""
	@echo "Step 1/4. Building instrumented executable ..."
	$(MAKE) $(PROFILE_MAKE)
	@echo ""
	@echo "Step 2/4. Running benchmark for pgo-build ..."
ifeq ($(IS_CLANG),1)
	LLVM_PROFILE_FILE="profdir/pgo_%m.profraw" ./$(EXE) bench > PGOBENCH.out 2>&1
	$(XCRUN) $(LLVM_PROFDATA) merge -output=profdir/stockfish_4pc.profdata profdir/*.profraw
else
	./$(EXE) bench > PGOBENCH.out 2>&1
endif
	tail -n 4 PGOBENCH.out
	@echo ""
	@echo "Step 3/4. Building optimized executable ..."
	$(MAKE) objclean
	$(MAKE) $(PROFILE_USE)
	@echo ""
	@echo "Step 4/4. Deleting profile data ..."
	$(MAKE) profileclean

# GCC PGO
gcc-profile-make:
	@mkdir -p profdir
	$(MAKE) EXTRACXXFLAGS='-fprofile-generate=profdir' EXTRALDFLAGS='-fprofile-generate=profdir -lgcov' all

gcc-profile-use:
	$(MAKE) EXTRACXXFLAGS='-fprofile-use=profdir -fno-peel-loops -fno-tracer' EXTRALDFLAGS='-fprofile-use=profdir -lgcov' all

# Clang PGO
clang-profile-make:
	@mkdir -p profdir
	$(MAKE) EXTRACXXFLAGS='-fprofile-instr-generate' EXTRALDFLAGS='-fprofile-instr-generate' all

clang-profile-use:
	$(MAKE) EXTRACXXFLAGS='-fprofile-instr-use=profdir/stockfish_4pc.profdata' EXTRALDFLAGS='-fprofile-instr-use=profdir/stockfish_4pc.profdata' all

objclean:
	rm -f $(EXE) $(OBJS) $(DEPS)

profileclean:
	rm -rf profdir PGOBENCH.out *.gcda *.gcno nnue/*.gcda nnue/*.gcno tools/*.gcda tools/*.gcno *.profraw *.profdata

clean: objclean profileclean
	rm -f $(BUILD_SHA_FILE) $(BUILD_DATE_FILE) $(BUILD_DIFFINDEX_FILE)
