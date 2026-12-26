CC       ?= gcc
ARM_CC   ?= arm-none-eabi-gcc
ARM_SIZE ?= arm-none-eabi-size

BUILD    := build
WARN     := -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror
SAN      := -fsanitize=address,undefined -fno-sanitize-recover=all
HOST_CF  := -std=c11 -O1 -g $(WARN) -Iinclude -isystem third_party/unity
HDRS     := include/lps22hh.h src/lps22reg.h test/fake_dev.h
SRCS     := src/lps22hh.c test/fake_dev.c test/test_drv.c
UNITY_C  := third_party/unity/unity.c

.PHONY: all test coverage fw-check lint analyze mutate check clean
all: test

$(BUILD):
	mkdir -p $(BUILD)

# Unity is third-party; don't hold it to our warning set.
$(BUILD)/unity.o: $(UNITY_C) | $(BUILD)
	$(CC) -std=c11 -O1 -g -Ithird_party/unity -c $< -o $@

$(BUILD)/test_drv: $(SRCS) $(HDRS) $(BUILD)/unity.o
	$(CC) $(HOST_CF) $(SAN) $(SRCS) $(BUILD)/unity.o -o $@

test: $(BUILD)/test_drv
	./$<

coverage: $(BUILD)/unity.o
	rm -rf $(BUILD)/cov && mkdir -p $(BUILD)/cov
	$(CC) $(HOST_CF) -O0 --coverage -c src/lps22hh.c -o $(BUILD)/cov/drv.o
	$(CC) $(HOST_CF) -O0 --coverage $(BUILD)/cov/drv.o test/fake_dev.c \
	    test/test_drv.c $(BUILD)/unity.o -o $(BUILD)/cov/t
	./$(BUILD)/cov/t > $(BUILD)/cov/test.log
	gcov -b -o $(BUILD)/cov drv.gcda | head -5
	mv *.gcov $(BUILD)/cov/
	@grep -q 'LPS22HH_init' $(BUILD)/cov/lps22hh.c.gcov
	@! grep -n '#####' $(BUILD)/cov/lps22hh.c.gcov
	@! grep -nE '^branch .*(taken 0%|never executed)' \
	    $(BUILD)/cov/lps22hh.c.gcov

fw-check: | $(BUILD)
	$(ARM_CC) -std=c11 -mcpu=cortex-m33 -mthumb -Os $(WARN) -Iinclude \
	    -ffreestanding -fstack-usage -c src/lps22hh.c \
	    -o $(BUILD)/lps22hh_m33.o
	$(ARM_SIZE) $(BUILD)/lps22hh_m33.o
	@cut -d: -f4- $(BUILD)/lps22hh_m33.su

# Driver rules: no heap, no printf, no //, 78 columns.
lint:
	@! grep -nE '\b(malloc|calloc|realloc|free|printf|puts)\s*\(' \
	    src/*.c src/*.h include/*.h
	@! grep -nE '(^|[^:])//' src/*.c src/*.h include/*.h test/*.c test/*.h
	@! grep -nE '.{79,}' src/*.c src/*.h include/*.h test/*.c test/*.h
	@! grep -nP '\t' src/*.c src/*.h include/*.h test/*.c test/*.h

analyze:
	cppcheck --std=c11 --enable=warning,style,performance,portability \
	    --inline-suppr --error-exitcode=1 -q -Iinclude src

# Plant known bugs in the driver; the tests must catch every one.
mutate:
	python3 tools/mutate.py

check: test coverage fw-check lint analyze mutate

clean:
	rm -rf $(BUILD)
