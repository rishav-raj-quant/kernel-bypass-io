CXX ?= g++
CXXFLAGS ?= -std=c++20 -O3 -march=native -Wall -Wextra -pthread -Iinclude

BUILD_DIR = build
TARGET = $(BUILD_DIR)/kernel_bypass_demo

.PHONY: all clean run test bench

all: $(TARGET)

$(TARGET): src/main.cpp
	@mkdir -p $(BUILD_DIR)
	$(CXX) $(CXXFLAGS) $< -o $@

run: $(TARGET)
	./$(TARGET)

test:
	python3 -m unittest discover -s tests

bench:
	python3 benchmarks/run_benchmarks.py 100000
	python3 benchmarks/generate_charts.py

clean:
	rm -rf $(BUILD_DIR) docs/benchmark_results.json docs/assets/*.svg
