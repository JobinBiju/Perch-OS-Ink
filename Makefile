# Desktop simulator. `make shots` renders every screen to sim-out/*.png, `make test` checks the refresh policy,
# `make fonts` regenerates the font data.
CXX ?= c++
SIM := build/sim
SRC := $(shell find src -name '*.h' -o -name '*.cpp')

$(SIM): $(SRC)
	@mkdir -p build
	$(CXX) -std=c++17 -O2 -Wall -Wextra -o $@ src/boards/sim/main.cpp

shots: $(SIM)
	@mkdir -p sim-out
	$(SIM) shot:sim-out/home-landscape.png open:settings shot:sim-out/settings-landscape-1.png key:next shot:sim-out/settings-landscape-2.png
	$(SIM) rot:1 shot:sim-out/home-portrait.png open:settings shot:sim-out/settings-portrait-1.png key:next shot:sim-out/settings-portrait-2.png
	$(SIM) open:settings key:next tap:380,108 shot:sim-out/settings-dark.png

test: $(SIM)
	sh tests/refresh.sh $(SIM)

fonts:
	python tools/fontgen.py

clean:
	rm -rf build sim-out

.PHONY: shots test fonts clean
