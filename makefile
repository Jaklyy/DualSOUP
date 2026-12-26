MAKEFLAGS := -j

RELDIR := build
DEBDIR := build
SANDIR := build
MISCDIR := build

OBJDIR := /obj

SRCDIR := src

LIBDIRS := -L/opt/homebrew/lib -L/opt/homebrew/include

LIBS := -lSDL3

CC := clang
CXX := clang++
CFLAGS := -MP -MMD -std=gnu23 -fwrapv -Wimplicit-fallthrough -Wall -Wextra -Werror=implicit-fallthrough -Isrc -Ilibs -mno-ms-bitfields
CPPFLAGS := -MP -MMD -std=gnu++23 -fwrapv -Wimplicit-fallthrough -Wall -Wextra -Werror=implicit-fallthrough -Isrc -Ilibs -mno-ms-bitfields

ifeq ($(FPS), 1) # monitor performance -- outputs frametime info via printf
	CFLAGS += -DFPSLOG
endif
ifeq ($(AUDMP), 1) # dump raw 2 channel 16 bit pcm audio to audioout.bin
	CFLAGS += -DDUMPAUDIO
endif
ifeq ($(GPUST), 1) # disable multithreaded ppus and gpu for testing purposes -- also disables per-pixel ppu & gpu emulation and vram timings
	CFLAGS += -DSINGLETHREADRASTER
endif
ifeq ($(GENPGO), 1) # generate pgo data
	CFLAGS += -fprofile-generate=prof
endif
ifeq ($(USEPGO), 1) # use converted pgo data
	CFLAGS += -fprofile-use=prof
endif
ifeq ($(NOLOG), 1) # disable misc logging prints, purposeful crash prints and FPS prints still occur
	CFLAGS += -DNOLOGGING
endif
ifeq ($(DIRBOOT), 1) # boot rom file directly, requires unencrypted rom
	CFLAGS += -DUSEDIRECTBOOT
endif
ifeq ($(USEGCC), 1) # compile with gcc, not recommended, its pretty slow
	CC := gcc
	CXX := g++
endif
ifeq ($(USECROSSGCC), 1) # used to compile for windows on linux via gcc
	CC := i686-w64-mingw32-gcc
	CXX := i686-w64-mingw32-g++
endif
ifneq ($(NOSAFETY), 1) # disable sanity checking if NOSAFETY is 1, always applied if built as release
	ifneq ($(REL), 1)
	CFLAGS += -DSANITYCHECK
	endif
endif
ifeq ($(NOSAFETY), 0) # force enable sanity checking if NOSAFETY is explicitly 0 for release builds
	ifeq ($(REL), 1)
	CFLAGS += -DSANITYCHECK
	endif
endif


ifeq ($(DEB), 1) # debug build
	BUILDDIR := $(DEBDIR)
	CFLAGS += -march=x86-64-v3 -g -O0
	CPPFLAGS += -march=x86-64-v3 -g -O0
else
ifeq ($(SAN), 1) # debug w/ sanitizers
	BUILDDIR := $(SANDIR)
	CFLAGS += -march=x86-64-v3 -g -Og -fsanitize=undefined -fsanitize=address
	CPPFLAGS += -march=x86-64-v3 -g -Og -fsanitize=undefined -fsanitize=address
else
ifeq ($(REL), 1) # release build
	BUILDDIR := $(RELDIR)
	CFLAGS += -march=x86-64-v3 -O3 -flto=auto
	CPPFLAGS += -march=x86-64-v3 -O3 -flto=auto
else # standard build
	BUILDDIR := $(MISCDIR)
	CFLAGS += -mtune=native -O3 -flto=auto -g
# dont use lto for cppflags to keep the build times half-sane
	CPPFLAGS += -mtune=native -O3 -g
endif
endif
endif

OBJS := $(shell find $(SRCDIR) -name '*.c')
OBJS += $(shell find libs/imgui -maxdepth 1 -name '*.cpp')
OBJS := $(OBJS:%=$(BUILDDIR)$(OBJDIR)/%.o)

DEPS := $(OBJS:.o=.d)

$(BUILDDIR)$(OBJDIR)/%.c.o: %.c
	@mkdir -p $(dir $@)
	@echo $<
	@$(CC) $(CFLAGS) -c $< -o $@

$(BUILDDIR)$(OBJDIR)/%.cpp.o: %.cpp
	@mkdir -p $(dir $@)
	@echo $<
	@$(CXX) $(CPPFLAGS) -Wno-unused-function -c $< -o $@

$(BUILDDIR)/DualSOUP: $(OBJS)
	@echo linking...
	@$(CXX) $(CPPFLAGS) $(CFLAGS) $^ -o $@ $(LIBDIRS) $(LIBS)

.PHONY: clean
clean:
	@rm -rf build

-include $(DEPS)