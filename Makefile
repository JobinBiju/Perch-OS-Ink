# Desktop simulator. `make shots` renders every screen to sim-out/*.png; `make fonts` regenerates the font data.
CXX ?= c++
SIM := build/sim
SRC := $(shell find src -name '*.h' -o -name '*.cpp')

$(SIM): $(SRC)
	@mkdir -p build
	$(CXX) -std=c++17 -O2 -Wall -Wextra -o $@ src/boards/sim/main.cpp

shots: $(SIM)
	@mkdir -p sim-out
	$(SIM) home 0 sim-out/home-landscape.png
	$(SIM) home 1 sim-out/home-portrait.png
	$(SIM) settings 0 sim-out/settings-landscape-1.png 0
	$(SIM) settings 0 sim-out/settings-landscape-2.png 1
	$(SIM) settings 1 sim-out/settings-portrait-1.png 0
	$(SIM) settings 1 sim-out/settings-portrait-2.png 1

fonts:
	python tools/fontgen.py

clean:
	rm -rf build sim-out

.PHONY: shots fonts clean
