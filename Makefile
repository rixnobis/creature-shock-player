TARGET := player
BUILD ?= Release

PACKAGES := sdl3

IMGUI_DIR := third_party/imgui

SRCS := $(wildcard src/*.cpp)
SRCS += $(IMGUI_DIR)/imgui.cpp
SRCS += $(IMGUI_DIR)/imgui_demo.cpp
SRCS += $(IMGUI_DIR)/imgui_draw.cpp
SRCS += $(IMGUI_DIR)/imgui_tables.cpp
SRCS += $(IMGUI_DIR)/imgui_widgets.cpp
SRCS += $(IMGUI_DIR)/backends/imgui_impl_sdl3.cpp
SRCS += $(IMGUI_DIR)/backends/imgui_impl_sdlrenderer3.cpp

CXXFLAGS += -std=c++2b
CPPFLAGS += -g
CPPFLAGS += -I$(IMGUI_DIR) -I$(IMGUI_DIR)/backends
CPPFLAGS += -Wall -Wextra
CPPFLAGS_Release += -O3
CPPFLAGS_Debug += -O0

LDFLAGS += -g

LD := $(CXX)

CPPFLAGS_PKGCONFIG := $(shell pkg-config --cflags $(PACKAGES))
LDFLAGS_PKGCONFIG := $(shell pkg-config --libs $(PACKAGES))

CPPFLAGS += $(CPPFLAGS_PKGCONFIG)
LDFLAGS += $(LDFLAGS_PKGCONFIG)

OBJS := $(addprefix objs/$(BUILD)/,$(patsubst %.cpp,%.o,$(filter %.cpp,$(SRCS))))

DEPS += $(addprefix deps/$(BUILD)/,$(patsubst %.cpp,%.dep,$(filter %.cpp,$(SRCS))))

CP ?= cp
MKDIRP ?= mkdir -p
RM := rm -rf

all: dep $(TARGET)

bins/$(BUILD)/$(TARGET): $(OBJS) $(LIBS)
	@$(MKDIRP) $(dir $@)
	$(LD) -o $@ $(OBJS) $(LIBS) $(LDFLAGS)

$(TARGET): bins/$(BUILD)/$(TARGET)
	$(CP) $< $@

objs/$(BUILD)/%.o: %.cpp
	@$(MKDIRP) $(dir $@)
	$(CXX) -c -o $@ $< $(CPPFLAGS) $(EXTRA_CPPFLAGS) $(CXXFLAGS)

deps/$(BUILD)/%.dep: %.cpp
	@$(MKDIRP) $(dir $@)
	$(CXX) $(CPPFLAGS) $(EXTRA_CPPFLAGS) $(CXXFLAGS) -M -MT objs/$(BUILD)/$*.o -MF $@ $*.cpp

clean:
	$(RM) $(OBJS) $(TARGET) bins/$(BUILD)/$(TARGET) $(DEPS)

cleanall:
	$(RM) bins objs deps

gitclean:
	git clean -f -d -x
	git submodule foreach --recursive git clean -f -d -x

dep: $(DEPS)

.PHONY: all dep clean cleanall gitclean $(TARGET)

ifneq ($(MAKECMDGOALS), clean)
ifneq ($(MAKECMDGOALS), cleanall)
ifneq ($(MAKECMDGOALS), gitclean)
-include $(DEPS)
endif
endif
endif
