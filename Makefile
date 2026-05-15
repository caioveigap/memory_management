CC ?= gcc

SRC_DIR := src
OBJ_DIR := obj
BIN_DIR := bin
TEST_DIR := test

CORE_SRCS := \
	$(SRC_DIR)/vm.c \
	$(SRC_DIR)/registry.c \
	$(SRC_DIR)/arena.c \
	$(SRC_DIR)/pool.c \
	$(SRC_DIR)/heap.c \
	$(SRC_DIR)/memory.c

CORE_OBJS := $(patsubst $(SRC_DIR)/%.c,$(OBJ_DIR)/%.o,$(CORE_SRCS))

INTEGRATION_TEST := $(BIN_DIR)/integration_allocator_test

CFLAGS_COMMON := -Wall -Wextra -Wpedantic -std=c11 -Iinclude
CFLAGS_DEBUG := $(CFLAGS_COMMON) -g -O0 -DDEBUG
CFLAGS_RELEASE := $(CFLAGS_COMMON) -O2 -DNDEBUG
SANITIZER_FLAGS := -fsanitize=address,undefined -fno-omit-frame-pointer

ifdef DEBUG
	CFLAGS := $(CFLAGS_DEBUG)
else
	CFLAGS := $(CFLAGS_RELEASE)
endif

ifdef SANITIZE
	CFLAGS += $(SANITIZER_FLAGS)
	LDFLAGS += $(SANITIZER_FLAGS)
endif

all: $(INTEGRATION_TEST)

$(OBJ_DIR) $(BIN_DIR):
	mkdir -p $@

$(OBJ_DIR)/%.o: $(SRC_DIR)/%.c | $(OBJ_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(INTEGRATION_TEST): $(TEST_DIR)/integration_allocator_test.c $(CORE_OBJS) | $(BIN_DIR)
	$(CC) $(CFLAGS) $< $(CORE_OBJS) $(LDFLAGS) -o $@

test: $(INTEGRATION_TEST)
	ASAN_OPTIONS=detect_leaks=0 ./$(INTEGRATION_TEST)

debug: clean
	$(MAKE) test DEBUG=1

sanitize: clean
	ASAN_OPTIONS=detect_leaks=0 $(MAKE) test DEBUG=1 SANITIZE=1

clean:
	rm -rf $(OBJ_DIR) $(BIN_DIR)

.PHONY: all test debug sanitize clean
