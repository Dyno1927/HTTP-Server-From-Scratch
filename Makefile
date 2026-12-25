CXX      = clang++
CXXFLAGS = -std=c++20 -Wall -Wextra -g -O0 -IInclude -pthread
SAN      = -fsanitize=address,undefined

SRCS := $(wildcard Src/*.cpp)
OBJS := $(patsubst Src/%.cpp,Build/%.o,$(SRCS))

all: $(if $(strip $(SRCS)),Build/Server)

Build/Server: $(OBJS)
	$(CXX) $(CXXFLAGS) -o $@ $^

Build/%.o: Src/%.cpp | Build
	$(CXX) $(CXXFLAGS) -c $< -o $@

Build:
	mkdir -p Build

run: Build/Server
	./Build/Server

# parser unit tests. compiles Tests/*.cpp against the parser implementation.
TESTS := $(filter-out Build/FuzzParser,$(patsubst Tests/%.cpp,Build/%,$(wildcard Tests/*.cpp)))

test: $(TESTS)
	@for t in $(TESTS); do echo "== $$t =="; ./$$t || exit 1; done

Build/ParserTests: Tests/ParserTests.cpp Src/HTTPParser.cpp | Build
	$(CXX) $(CXXFLAGS) -o $@ $^

# router unit tests. compiles against the router + response + parser impls.
Build/RouterTests: Tests/RouterTests.cpp Src/Router.cpp Src/HTTPResponse.cpp Src/HTTPParser.cpp | Build
	$(CXX) $(CXXFLAGS) -o $@ $^

# static file handler tests
Build/StaticFileHandlerTests: Tests/StaticFileHandlerTests.cpp Src/StaticFileHandler.cpp Src/HTTPResponse.cpp | Build
	$(CXX) $(CXXFLAGS) -o $@ $^

# response serialization tests
Build/ResponseTests: Tests/ResponseTests.cpp Src/HTTPResponse.cpp | Build
	$(CXX) $(CXXFLAGS) -o $@ $^

# concurrency harness (Lesson 0, Phase 10): real server via public API + raw-socket clients
Build/ServerConcurrencyTests: Tests/ServerConcurrencyTests.cpp Src/Server.cpp Src/Router.cpp Src/HTTPResponse.cpp Src/HTTPParser.cpp Src/StaticFileHandler.cpp | Build
	$(CXX) $(CXXFLAGS) -o $@ $^

# libFuzzer smoke target (manual)
fuzz: Build/FuzzParser
	./Build/FuzzParser -max_total_time=30 -rss_limit_mb=256

Build/FuzzParser: Tests/FuzzParser.cpp Src/HTTPParser.cpp | Build
	clang++ -std=c++20 -g -O1 -IInclude -fsanitize=fuzzer,address,undefined -o $@ $^

san:
	$(MAKE) clean
	$(MAKE) CXXFLAGS="$(CXXFLAGS) $(SAN)" all

.PHONY: all run san clean test
clean:
	rm -rf Build
