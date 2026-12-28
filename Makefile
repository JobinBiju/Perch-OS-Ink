# Desktop simulator. `make sim` opens the clickable simulator at http://127.0.0.1:8765, `make shots` renders every screen to sim-out/*.png, `make test` checks the refresh policy,
# `make fonts` regenerates the font data and `make book` the sample book.
CXX ?= c++
SIM := build/sim
SRC := $(shell find src -name '*.h' -o -name '*.cpp')

HB := build/harfbuzz.o
FONTPACKS := $(addprefix build/fonts/,$(shell python3 tools/mlfont.py --names))
LATINPACKS := $(addprefix build/fonts/,$(shell python3 tools/fontgen.py --names))

$(HB): lib/harfbuzz/src/harfbuzz_perch.cc
	@mkdir -p build
	$(CXX) -std=c++17 -O2 -w -c -o $@ $<

$(SIM): $(SRC) $(HB)
	@mkdir -p build
	$(CXX) -std=c++17 -O2 -Wall -Wextra -Ilib/harfbuzz/src -o $@ src/boards/sim/main.cpp $(HB) -lz

# the font packs: Malayalam (tools/mlfont.py) and the Latin reading faces that are not built in (tools/fontgen.py);
# the service hands out these files, and the firmware carries notoserif's
mlfonts: $(FONTPACKS) $(LATINPACKS)
build/fonts/latin.stamp: tools/fontgen.py
	python3 tools/fontgen.py --packs && touch $@
$(LATINPACKS): build/fonts/latin.stamp ;
build/fonts/%.pfp: tools/mlfont.py
	python3 tools/mlfont.py $(firstword $(subst ., ,$*))

sim: $(SIM)
	python3 tools/simview.py

shots: $(SIM)
	@mkdir -p sim-out
	$(SIM) shot:sim-out/home-landscape.png open:settings shot:sim-out/settings-landscape.png tap:700,392 shot:sim-out/settings-dark.png
	$(SIM) rot:1 shot:sim-out/home-portrait.png open:settings shot:sim-out/settings-portrait.png key:next shot:sim-out/settings-portrait-2.png
	$(SIM) open:books shot:sim-out/library-landscape.png tap:200,200 tap:400,240 shot:sim-out/reading-landscape.png tap:192,434 key:next shot:sim-out/page-landscape.png tap:400,240 tap:480,434 shot:sim-out/chapters-landscape.png
	$(SIM) rot:1 open:books shot:sim-out/library-portrait.png tap:200,200 tap:240,400 shot:sim-out/reading-portrait.png tap:240,730 shot:sim-out/page-portrait.png tap:240,400 tap:128,624 shot:sim-out/chapters-portrait.png
	$(SIM) rot:1 open:books tap:200,200 long:100,250 tap:300,390 shot:sim-out/highlight-portrait.png tap:350,736 key:next tap:400,28 shot:sim-out/bookmarked-portrait.png key:next long:100,300 tap:200,350 tap:350,736 tap:240,400 tap:350,624 shot:sim-out/notes-portrait.png key:select tap:300,290 shot:sim-out/goto-portrait.png
	$(SIM) rot:1 open:books tap:200,200 key:next key:select sleep shot:sim-out/sleep-portrait.png rot:0 key:next sleep shot:sim-out/sleep-landscape.png
	$(SIM) keylong:next key:next key:next shot:sim-out/home-focus.png
	$(SIM) -root sim-out/widgets-root -cloud sim-data/cloud swipe:up shot:sim-out/home-widgets-landscape.png rot:1 shot:sim-out/home-apps-portrait.png
	$(SIM) pull shot:sim-out/control-landscape.png rot:1 shot:sim-out/control-portrait.png
	$(SIM) tap:700,150 shot:sim-out/weather-landscape.png key:select tap:530,360 shot:sim-out/spotify-landscape.png key:select tap:700,360 tap:400,152 shot:sim-out/wifi-landscape.png tap:600,364 shot:sim-out/keyboard-landscape.png
	$(SIM) -card sim-data/flash rot:1 tap:350,610 shot:sim-out/weather-portrait.png key:select tap:130,730 shot:sim-out/spotify-portrait.png key:select open:settings tap:240,152 shot:sim-out/wifi-portrait.png key:select tap:240,232 shot:sim-out/location-portrait.png key:select key:next tap:240,312 shot:sim-out/battery-portrait.png key:select tap:240,392 shot:sim-out/storage-portrait.png key:select tap:240,472 shot:sim-out/portal-portrait.png key:select tap:240,552 shot:sim-out/about-portrait.png

# each test keeps to a folder of its own, so they run side by side: `make test` starts them all, `make test-reader` one
TESTS := home refresh reader screens manga articles games_word games_mines games_sudoku games_solitaire malayalam update move
test:
	@$(MAKE) --no-print-directory $(SIM) $(FONTPACKS) $(LATINPACKS)
	@$(MAKE) --no-print-directory -j6 $(addprefix test-,$(TESTS))
$(addprefix test-,$(TESTS)): test-%: $(SIM) $(FONTPACKS) $(LATINPACKS)
	@sh tests/$*.sh $(SIM)

fonts:
	python tools/fontgen.py

book:
	python tools/sample_book.py

clean:
	rm -rf build sim-out

.PHONY: sim shots test $(addprefix test-,$(TESTS)) fonts mlfonts book clean
