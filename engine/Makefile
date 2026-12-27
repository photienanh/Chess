# make            : build engine cho máy này (nhúng sẵn nets/best.nnue)
# make windows    : build uetchess.exe bằng mingw-w64 (cần x86_64-w64-mingw32-g++)
# make trainer    : build chương trình huấn luyện
CXX ?= g++
WINCXX ?= x86_64-w64-mingw32-g++
ARCH ?= native
FLAGS = -O3 -std=c++20 -Wall -Wno-misleading-indentation
SRC = src/main.cpp src/search.h src/nnue.h src/chess.h nets/best.nnue

all: uetchess
uetchess: $(SRC)
	$(CXX) $(FLAGS) -march=$(ARCH) -DEMBED='"nets/best.nnue"' src/main.cpp -o $@ -lpthread
windows: $(SRC)
	$(WINCXX) $(FLAGS) -march=x86-64-v3 -static -DEMBED='"nets/best.nnue"' src/main.cpp -o uetchess.exe -lpthread
trainer: src/trainer.cpp src/nnue.h src/chess.h
	$(CXX) $(FLAGS) -march=$(ARCH) -ffast-math src/trainer.cpp -o $@ -lpthread
clean:
	rm -f uetchess uetchess.exe trainer
.PHONY: all windows clean
