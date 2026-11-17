# Desktop simulator. `make sim` opens the clickable simulator at http://127.0.0.1:8765, `make shots` renders every screen to sim-out/*.png, `make test` checks the refresh policy,
# `make fonts` regenerates the font data and `make book` the sample book.
CXX ?= c++
SIM := build/sim
SRC := $(shell find src -name '*.h' -o -name '*.cpp')

$(SIM): $(SRC)
	@mkdir -p build
	$(CXX) -std=c++17 -O2 -Wall -Wextra -o $@ src/boards/sim/main.cpp

sim: $(SIM)
	python3 tools/simview.py

shots: $(SIM)
	@mkdir -p sim-out
	$(SIM) shot:sim-out/home-landscape.png open:settings shot:sim-out/settings-landscape-1.png key:next shot:sim-out/settings-landscape-2.png
	$(SIM) rot:1 shot:sim-out/home-portrait.png open:settings shot:sim-out/settings-portrait-1.png key:next shot:sim-out/settings-portrait-2.png
	$(SIM) open:settings key:next tap:380,108 shot:sim-out/settings-dark.png
	$(SIM) open:books shot:sim-out/library-landscape.png tap:200,70 shot:sim-out/page-landscape.png tap:200,120 shot:sim-out/menu-landscape.png tap:200,132 shot:sim-out/chapters-landscape.png
	$(SIM) rot:1 open:books tap:120,70 shot:sim-out/page-portrait.png key:next shot:sim-out/page-portrait-2.png tap:120,200 shot:sim-out/menu-portrait.png

test: $(SIM)
	sh tests/refresh.sh $(SIM)
	sh tests/reader.sh $(SIM)

fonts:
	python tools/fontgen.py

book:
	python tools/sample_book.py

clean:
	rm -rf build sim-out

.PHONY: sim shots test fonts book clean
