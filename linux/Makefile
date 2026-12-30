CXX ?= g++
CXXFLAGS ?= -O2
CPPFLAGS ?=
FLAGS = $(CPPFLAGS) $(CXXFLAGS) -I../src -std=c++20 -Wall -Wextra -Werror -pthread
LIBS = $(LDFLAGS) -ldl
OUT = ../build/linux
VERSION := $(shell sed -n 's/^#define DEEPCLOCK_VERSION "\(.*\)"/\1/p' ../src/version.h)
HEADERS = app.h hardware.h panel.h ../src/cli.h ../src/diagnostics.h ../src/clock.h ../src/version.h
SOURCES = main.cpp app.cpp hardware.cpp panel.cpp ui.cpp ../src/cli.cpp ../src/diagnostics.cpp
ARCHIVE = ../release/DeepClock-$(VERSION)-linux-$(shell uname -m).tar.gz

.PHONY: all test package
all: $(OUT)/deepclock

$(OUT):
	mkdir -p $@

$(OUT)/deepclock: $(SOURCES) $(HEADERS) Makefile | $(OUT)
	$(CXX) $(FLAGS) $(SOURCES) $(LIBS) -o $@

$(OUT)/sensors_test: ../tests/linux_sensors.cpp hardware.cpp panel.cpp $(HEADERS) | $(OUT)
	$(CXX) $(FLAGS) $(filter %.cpp,$^) $(LIBS) -o $@

$(OUT)/cli_test: ../tests/cli_test.cpp ../src/cli.cpp $(HEADERS) | $(OUT)
	$(CXX) $(FLAGS) $(filter %.cpp,$^) $(LIBS) -o $@

$(OUT)/log_test: ../tests/log_test.cpp ../src/diagnostics.cpp $(HEADERS) | $(OUT)
	$(CXX) $(FLAGS) -DDEEPCLOCK_LOG_TEST $(filter %.cpp,$^) $(LIBS) -o $@

test: $(OUT)/sensors_test $(OUT)/cli_test $(OUT)/log_test $(OUT)/deepclock
	$(OUT)/sensors_test
	$(OUT)/cli_test
	$(OUT)/log_test
	$(OUT)/deepclock --version --json

package: $(OUT)/deepclock
	test -n "$(VERSION)"
	mkdir -p ../release
	tar --owner=0 --group=0 --numeric-owner --mtime='2026-01-01 00:00Z' \
	    -czf "$(ARCHIVE)" 70-deepclock.rules -C "$(abspath $(OUT))" deepclock \
	    -C "$(abspath ..)" LICENSE README.md README.ru.md CHANGELOG.md docs/LINUX.md docs/CLI.md docs/BUILD.md docs/LOGGING.md docs/settings-en.png docs/settings-ru.png docs/cpu-ru.png vendor/PawnIO/NOTICE.md vendor/PawnIO/COPYING vendor/PawnIO/AMDFamily17.p vendor/PawnIO/IntelMSR.p
	sha256sum "$(ARCHIVE)"
