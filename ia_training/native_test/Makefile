CXX ?= clang++
LIB = ../../libraries/EspTinyIA/src
SRCS = $(wildcard $(LIB)/*.cpp)
CXXFLAGS = -std=c++17 -O2 -Wall -Wextra -ffp-contract=off -I$(LIB) -I../../ia_texto_esp32

all: build/tinyia_native build/test_ops

build/tinyia_native: main.cpp $(SRCS) $(wildcard $(LIB)/*.h) ../../ia_texto_esp32/model_weights.h
	@mkdir -p build
	$(CXX) $(CXXFLAGS) main.cpp $(SRCS) -o $@

# Variante H=128: main.cpp hace #include "model_weights.h"; un shim en build/h128 lo redirige.
build/tinyia_native_h128: main.cpp $(SRCS) $(wildcard $(LIB)/*.h) ../../ia_texto_esp32/model_weights_h128.h
	@mkdir -p build/h128
	@echo '#include "../../../../ia_texto_esp32/model_weights_h128.h"' > build/h128/model_weights.h
	$(CXX) -Ibuild/h128 $(CXXFLAGS) main.cpp $(SRCS) -o $@

h128: build/tinyia_native_h128

build/test_ops: test_ops.cpp $(SRCS) $(wildcard $(LIB)/*.h)
	@mkdir -p build
	$(CXX) $(CXXFLAGS) test_ops.cpp $(SRCS) -o $@

test: all
	./build/test_ops
	./build/tinyia_native --selftest

clean:
	rm -rf build

.PHONY: all test clean h128
