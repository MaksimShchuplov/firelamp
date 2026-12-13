CXX    ?= g++
# json_number.h is tested against the real ArduinoJson that PlatformIO fetched (`pio pkg install -e esp32s3`).
ARDUINOJSON ?= ../../.pio/libdeps/esp32s3/ArduinoJson/src
CXXFLAGS = -std=c++17 -Wall -Wextra -Werror -I. -Iunity -I$(ARDUINOJSON)
SANFLAGS = -std=c++17 -Wall -Wextra -Werror -I. -Iunity -I$(ARDUINOJSON) -O1 -g -fno-omit-frame-pointer \
           -fsanitize=address,undefined,float-cast-overflow,float-divide-by-zero -fno-sanitize-recover=all
# -x c++: unity.c is built as C++ on purpose; clang++ (g++ on macOS) warns about the implicit form, an error under -Werror.
SRC      = -x c++ test_main.cpp unity/unity.c

.PHONY: all sanitize clean arduinojson

all: arduinojson
	$(CXX) $(CXXFLAGS) $(SRC) -o test_native && ./test_native

# The same tests under ASan/UBSan; slower and toolchain-dependent, so not part of `make test`.
sanitize: arduinojson
	$(CXX) $(SANFLAGS) $(SRC) -o test_native_san && ./test_native_san

# A fresh clone has no .pio yet: say what to run instead of a missing-header error.
arduinojson:
	@test -f $(ARDUINOJSON)/ArduinoJson.h || { echo "ArduinoJson not found at $(ARDUINOJSON): run 'pio pkg install -e esp32s3' in the repo root, or set ARDUINOJSON=<path to its src>"; exit 1; }

clean:
	rm -f test_native test_native_san
