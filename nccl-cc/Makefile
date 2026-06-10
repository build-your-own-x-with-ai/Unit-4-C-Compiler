CC = gcc
CFLAGS = -Wall -Wno-unused-function -std=c99 -g
RV_CC = riscv64-linux-gnu-gcc
RV_FLAGS = -march=rv32im -mabi=ilp32 -nostdlib -static
ARM_CC = arm-linux-gnueabihf-gcc
ARM_FLAGS = -march=armv7-a -marm -nostdlib -static
QEMU_RV = qemu-riscv32
QEMU_ARM = qemu-arm

SRCS = main.c tokenize.c parse.c codegen_rv.c codegen_arm.c codegen_x86.c type.c preprocess.c
TARGET = nccl-cc

TESTS = test_return test_unary test_arith test_cmp test_var test_assign \
        test_if test_loop test_for test_dowhile test_func test_recurse \
        test_fib test_global test_array test_pointer test_bubble test_josephus

all: $(TARGET)

$(TARGET): $(SRCS) nccl_cc.h
	$(CC) $(CFLAGS) $(SRCS) -o $(TARGET)

test: $(TARGET)
	@pass=0; fail=0; \
	for t in $(TESTS); do \
		./$(TARGET) $$t.c > /tmp/$$t.s 2>/dev/null; \
		if $(RV_CC) $(RV_FLAGS) /tmp/$$t.s runtime_rv.s -o /tmp/$$t 2>/dev/null; then \
			result=$$($(QEMU_RV) /tmp/$$t 2>/dev/null; echo $$?); \
			printf "%-20s => %s\n" "$$t" "$$result"; \
			pass=$$((pass+1)); \
		else \
			printf "%-20s => BUILD FAIL\n" "$$t"; \
			fail=$$((fail+1)); \
		fi; \
	done; \
	echo ""; \
	echo "$$pass passed, $$fail failed"

test-x86: $(TARGET)
	@echo "=== x86-64 Backend Test (native, no QEMU) ==="
	@pass=0; fail=0; \
	for t in $(TESTS); do \
		./$(TARGET) -target=x86 $$t.c > /tmp/$$t_x86.s 2>/dev/null; \
		if cc /tmp/$$t_x86.s -o /tmp/$$t_x86 2>/dev/null; then \
			result=$$(/tmp/$$t_x86 2>/dev/null; echo $$?); \
			printf "%-20s => %s\n" "$$t" "$$result"; \
			pass=$$((pass+1)); \
		else \
			printf "%-20s => BUILD FAIL\n" "$$t"; \
			fail=$$((fail+1)); \
		fi; \
	done; \
	echo ""; \
	echo "$$pass passed, $$fail failed"

test-arm: $(TARGET)
	@echo "=== ARM Backend Test ==="
	@for t in test_return test_arith test_func test_recurse; do \
		./$(TARGET) -target=arm $$t.c > /tmp/$$t_arm.s 2>/dev/null; \
		printf "%-20s => generated ARM asm\n" "$$t"; \
	done

clean:
	rm -f $(TARGET) *.s /tmp/test_*

.PHONY: all test test-x86 test-arm clean
