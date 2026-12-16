CXX ?= c++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra

stmtcount: stmtcount.cpp
	$(CXX) $(CXXFLAGS) -o $@ $<

test: stmtcount
	./stmtcount tests

clean:
	rm -f stmtcount

.PHONY: test clean
