CC      := cc
ROOT    := ../..
TARGET  := thread_unit_test
STUBINC := include

CFLAGS := \
    -std=c99 \
    -Wall -Wextra \
    -Wno-unused-parameter \
    -DTHREAD_UNIT_TEST \
    -DUL_UNIT_TEST=1 \
    -I$(STUBINC) \
    -I$(ROOT) \
    -g -O0

SRCS := \
    thread_unit_test.c \
    $(ROOT)/kernel/thread/thread.c \
    $(ROOT)/kernel/percpu/klock.c \
    $(ROOT)/kernel/time/sleep.c \
    $(ROOT)/kernel/time/timer_wheel.c

.PHONY: all run clean

all: $(TARGET)

$(TARGET): $(SRCS)
	$(CC) $(CFLAGS) $^ -o $@

run: $(TARGET)
	@echo "--- running thread unit tests ---"
	@./$(TARGET) && echo "THREAD UNIT TEST: PASS" || \
	    { echo "THREAD UNIT TEST: FAIL"; exit 1; }

clean:
	rm -f $(TARGET)
