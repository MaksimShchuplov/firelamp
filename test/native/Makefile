CXX    ?= g++
CXXFLAGS = -std=c++17 -Wall -Wextra -Werror -I. -Iunity
SANFLAGS = -std=c++17 -Wall -Wextra -Werror -I. -Iunity -O1 -g -fno-omit-frame-pointer \
           -fsanitize=address,undefined,float-cast-overflow,float-divide-by-zero -fno-sanitize-recover=all
# -x c++: unity.c is built as C++ on purpose; clang++ (g++ on macOS) warns about the implicit form, an error under -Werror.
SRC      = -x c++ test_main.cpp unity/unity.c

.PHONY: all sanitize clean

all:
	$(CXX) $(CXXFLAGS) $(SRC) -o test_native && ./test_native

# The same tests under ASan/UBSan; slower and toolchain-dependent, so not part of `make test`.
sanitize:
	$(CXX) $(SANFLAGS) $(SRC) -o test_native_san && ./test_native_san

clean:
	rm -f test_native test_native_san
