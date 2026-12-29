# Chess
This is a Chess game project built with Python and Pygame. The project supports both player-vs-player and player-vs-AI modes, with a graphical user interface.
## Features
- Graphical interface using Pygame.
- Supports single-player (vs AI) and two-player modes.
- **AI strength: about 3050 Elo with 1 thread, 3200 with 4 threads**, measured against Stockfish ([details](#ai-strength)).
- AI uses a C++ alpha-beta engine whose neural-network evaluation was learned by reinforcement learning (self-play). Falls back to a Python Minimax AI if the engine is not built.
- Full chess rules: castling, pawn promotion, en passant, checkmate, stalemate.
- Undo moves and reset the board.
- Highlights valid moves, last move, and special states (checkmate, stalemate).
## Directory Structure
```
Chess/
├── images/                # Folder containing chess piece images
│   └── [wp.png, wR.png, ...]
├── ChessMain.py           # Main file: GUI and game loop
├── ChessEngine.py         # Handles logic, state, and chess rules
├── SmartMoveFinder.py     # Picks the AI move: C++ engine first, Python minimax as fallback
├── EngineClient.py        # Talks to the C++ engine (UCI)
├── Evalute.py             # Board evaluation for the fallback AI
└── engine/                # C++ engine and RL training
    ├── src/               # chess.h (rules), nnue.h (network), search.h, main.cpp (UCI, self-play), trainer.cpp
    ├── nets/best.nnue     # Trained network, embedded into the engine at build time
    ├── rl.sh              # RL loop: self-play -> train -> match -> repeat
    ├── match.sh           # Network vs network
    └── elo.sh             # Elo measurement against Stockfish (limited strength)
```
## Main Files Explained

- **ChessMain.py**: Manages the GUI, main loop, and user events.
- **ChessEngine.py**: Stores board state, checks rules, generates valid moves.
- **Evalute.py**: Evaluates the board for the AI based on piece value and position.
- **SmartMoveFinder.py**: Minimax (with alpha-beta pruning) algorithm for AI move selection.
- **EngineClient.py**: Runs `engine/uetchess`. `MOVE_TIME_MS` sets the thinking time per move.
- **images/**: Contains chess piece images (png).

## Installation
### Option 1: Download the app (Windows, Linux, macOS)

1. Go to the [Releases](https://github.com/photienanh/Chess/releases) page.
2. Download the latest file for your computer:
   - Windows: `Chess.exe`
   - Linux (x86-64): `Chess-linux-x64.tar.gz`
   - macOS with Apple chip: `Chess-macos-arm64.zip`
   - macOS with Intel chip: `Chess-macos-x64.zip`
3. Extract it if needed, then double-click to play. The app is not code-signed, so Windows and macOS may show a warning the first time – No Python or Pygame installation required!
### Option 2: Run from source code (requires Python)
#### 1. Clone the repository
```bash
git clone https://github.com/photienanh/Chess
```
Alternatively, download the ZIP file from GitHub and extract it.
#### 2. Install Dependencies
Ensure Python (version >=3.7) is installed. If not, you can download and install it from the [official Python website](https://www.python.org/downloads/). Then, install the required library:
```bash
pip install pygame
```
#### 3. Build the AI engine
Requires `g++` with C++20 support (Linux). Without this step the game still runs, using the much weaker Python AI.
```bash
make -C engine
```
## Usage

- **If you chose Option 1 (Chess.exe):**  
  Just double-click `Chess.exe` to launch the game.

- **If you chose Option 2 (Run from source code):**
   After installing the requirements and downloading the project, open a terminal or command prompt, navigate to the project directory, and start the game with:
      ```bash
      python ChessMain.py
      ```
   This will launch the chess game window. You can then:
   - Choose the game mode (AI, one player, two players).
   - Click to select and move pieces.
   - Undo a move by pressing `z`.
   - Reset the board by pressing `r`.
   - When a pawn is promoted, select the piece you want to promote to.
## How the AI was trained
1. Generation 0 knows only the rules and the piece values 1/3/3/5/9. It plays against itself from random openings.
2. A small network (768 inputs per side, 256 hidden units, 8 output buckets) is trained from random weights. The target for each position mixes the game result with the engine's own search score.
3. The engine plays itself again with the new network, producing better data, and the loop repeats.

No human games and no evaluations from other engines are used. Everything runs on the CPU. Stockfish is used only to measure strength.

To continue training (needs `eng`, `trainer`, [fastchess](https://github.com/Disservin/fastchess) and Stockfish in `~/.cache/uetchess-rl`, or set `TOOLS`):
```bash
make -C engine uetchess trainer   # copy uetchess as "eng", and trainer, into the tools folder
engine/rl.sh 0 5                  # first and last generation
```
## AI strength
The engine plays at about **3050 Elo with 1 thread** and about **3200 Elo with 4 threads** on the scale of Stockfish's `UCI_Elo` setting. This is not a FIDE or CCRL rating. The app uses half of the logical CPUs, up to 8 threads.

Results of v2.1 against Stockfish 19 at 3 seconds + 0.03 seconds per move (the margin of error is about ±35 Elo with 1 thread, ±70 with 4 threads):

| Threads | Stockfish `UCI_Elo` | Games | Win | Draw | Loss | Score |
|---|---|---|---|---|---|---|
| 1 | 2500 | 100 | 93 | 2 | 5 | 94.0% |
| 1 | 2800 | 100 | 73 | 8 | 19 | 77.0% |
| 1 | 3000 | 100 | 46 | 20 | 34 | 56.0% |
| 1 | 3190 | 240 | 62 | 41 | 137 | 34.4% |
| 4 | 3190 | 100 | 47 | 12 | 41 | 53.0% |
## Contribution
Contributions are welcome! To contribute:
- Fork the repository.
- Create a new branch for your feature or bug fix.
- Submit a pull request with a clear description of your changes.