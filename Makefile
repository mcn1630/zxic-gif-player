# Makefile for GIF Player
# Designed for ARMv7 embedded systems (32MB RAM, 16MB Flash, uClibc)

# Auto-detect default Docker compiler path if it exists, otherwise fallback to arm-linux-
DOCKER_PREFIX = /root/buildroot-2015.08.1/output/host/usr/bin/arm-buildroot-linux-uclibcgnueabi-
ifneq ($(wildcard $(DOCKER_PREFIX)gcc),)
CROSS_COMPILE ?= $(DOCKER_PREFIX)
else
CROSS_COMPILE ?= arm-linux-
endif

CC            = $(CROSS_COMPILE)gcc
STRIP         = $(CROSS_COMPILE)strip

# Target binary name
TARGET = gif-player

# Source files
SRCS = gif-player.c gifdec.c
OBJS = $(SRCS:.c=.o)

# Compiler flags
# -Os: Optimize for size (ideal for 16MB Flash limit)
# -Wall -Wextra: Enable warnings
# -std=gnu99: Support C99 style 'for' loop declarations and GNU extensions
# -Wno-unused-result: Ignore warnings about unchecked read/write results in 3rd party gifdec code
# -fdata-sections -ffunction-sections: Package functions/data for stripping
CFLAGS ?= -Os -Wall -Wextra -std=gnu99 -Wno-unused-result -fdata-sections -ffunction-sections

# Linker flags
# -Wl,--gc-sections: Remove unused code to keep binary size small
LDFLAGS ?= -Wl,--gc-sections

# Support static linking via 'make STATIC=1'
STATIC ?= 0
ifeq ($(STATIC), 1)
LDFLAGS += -static
endif

.PHONY: all clean strip

all: $(TARGET) strip

$(TARGET): $(OBJS)
	$(CC) $(OBJS) -o $(TARGET) $(LDFLAGS)

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

strip: $(TARGET)
	$(STRIP) $(TARGET)

clean:
	rm -f $(OBJS) $(TARGET)
