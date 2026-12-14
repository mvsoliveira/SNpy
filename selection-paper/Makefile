# Builds the programs of the paper into bin/. Needs g++ with C++17 and OpenMP.
CXX ?= g++
CXXFLAGS ?= -O3 -std=c++17 -march=native -fopenmp

PROGRAMS = $(basename $(notdir $(wildcard programs/*.cpp)))

all: $(addprefix bin/,$(PROGRAMS))

bin/%: programs/%.cpp programs/netcore.hpp
	@mkdir -p bin
	$(CXX) $(CXXFLAGS) -o $@ $<

# Small end-to-end check: replay the test certificates; the damaged one must be refused.
test: bin/certcheck
	bin/certcheck 8 4 4 13 2 9 test-certificates/cert_8_4_4_13_2_9
	bin/certcheck 9 4 4 16 2 9 test-certificates/cert_9_4_4_16_2_9
	bin/certcheck 10 5 5 19 2 2 test-certificates/cert_10_5_5_19_2_2
	! bin/certcheck 9 4 4 16 2 9 test-certificates/tamper1s_pi

# The two checkers in checkers/ were written by language models from specification.txt.
# They are not built by "make all": read them first, or run them in a sandbox.
checkers: bin/checker_a bin/checker_b

bin/checker_%: checkers/checker_%.cpp
	@mkdir -p bin
	$(CXX) $(CXXFLAGS) -o $@ $<

clean:
	rm -rf bin

.PHONY: all test checkers clean
