TARGET := creature-shock-player
BUILD ?= Release

PACKAGES := sdl3
IMGUI_DIR := third_party/imgui

SRCS := $(wildcard src/*.cpp) $(wildcard src/fly/*.cpp)
SRCS += $(IMGUI_DIR)/imgui.cpp
SRCS += $(IMGUI_DIR)/imgui_demo.cpp
SRCS += $(IMGUI_DIR)/imgui_draw.cpp
SRCS += $(IMGUI_DIR)/imgui_tables.cpp
SRCS += $(IMGUI_DIR)/imgui_widgets.cpp
SRCS += $(IMGUI_DIR)/backends/imgui_impl_sdl3.cpp
SRCS += $(IMGUI_DIR)/backends/imgui_impl_sdlrenderer3.cpp

# "make sdl" builds the bundled SDL here; it is used when present.
SDL_PREFIX := $(CURDIR)/build/sdl
ifneq ($(wildcard $(SDL_PREFIX)/lib/pkgconfig/sdl3.pc),)
PKG_CONFIG := PKG_CONFIG_PATH=$(SDL_PREFIX)/lib/pkgconfig:$(PKG_CONFIG_PATH) pkg-config --static
else
PKG_CONFIG := pkg-config
endif

CXXFLAGS += -std=c++2b
CFLAGS += -std=c11
CPPFLAGS += -g -MMD -MP
CPPFLAGS += -I$(IMGUI_DIR) -I$(IMGUI_DIR)/backends -Ithird_party/Nuked-OPL3 -Ithird_party/TinySoundFont
CPPFLAGS += -Wall -Wextra
OPT_Release := -O2
OPT_Debug := -O0
LDFLAGS += -g

CPPFLAGS += $(OPT_$(BUILD))
CPPFLAGS += $(shell $(PKG_CONFIG) --cflags $(PACKAGES))
LDLIBS += $(shell $(PKG_CONFIG) --libs $(PACKAGES))

# The flying missions count on numbers wrapping around, and look at the game's memory as whatever it holds.
objs/$(BUILD)/src/fly/%.o: CPPFLAGS += -fwrapv -fno-strict-aliasing

OBJS := $(patsubst %.cpp,objs/$(BUILD)/%.o,$(SRCS)) objs/$(BUILD)/third_party/Nuked-OPL3/opl3.o

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CXX) -o $@ $(OBJS) $(LDFLAGS) $(LDLIBS)

objs/$(BUILD)/%.o: %.cpp Makefile
	@mkdir -p $(dir $@)
	$(CXX) -c -o $@ $< $(CPPFLAGS) $(CXXFLAGS)

objs/$(BUILD)/%.o: %.c Makefile
	@mkdir -p $(dir $@)
	$(CC) -c -o $@ $< $(CPPFLAGS) $(CFLAGS)

sdl:
	cmake -S third_party/SDL -B build/sdl-build -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=$(SDL_PREFIX) \
		-DCMAKE_INSTALL_LIBDIR=lib -DSDL_SHARED=OFF -DSDL_STATIC=ON -DSDL_TEST_LIBRARY=OFF
	cmake --build build/sdl-build --parallel
	cmake --install build/sdl-build

clean:
	rm -rf objs $(TARGET)

.PHONY: all sdl clean

-include $(OBJS:.o=.d)
