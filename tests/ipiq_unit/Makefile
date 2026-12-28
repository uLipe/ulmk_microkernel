ROOT := ../..
TARGET := /tmp/ipiq_unit_test
CFLAGS := -std=c11 -Wall -Wextra -Werror -g -O2

.PHONY: all gen_config run clean

all: $(TARGET)

# The transport has no generated configuration dependencies.
gen_config:

$(TARGET): ipiq_unit_test.c $(ROOT)/kernel/include/ulmk_ipiq.h
	$(CC) $(CFLAGS) -pthread -I$(ROOT) $< -o $@

run: $(TARGET)
	timeout 20s $(TARGET)

clean:
	rm -f $(TARGET)
