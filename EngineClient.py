"""Nói chuyện với engine C++ (engine/uetchess) qua giao thức UCI."""
import atexit
import os
import subprocess
import sys

MOVE_TIME_MS = 1000  # Thời gian nghĩ mỗi nước, tăng lên thì AI mạnh hơn
THREADS = min(8, max(1, (os.cpu_count() or 2) // 2))  # Số luồng, chừa nửa CPU cho giao diện và ứng dụng khác

_process = None
_failed = False


def _enginePath():
    base = getattr(sys, "_MEIPASS", os.path.dirname(os.path.abspath(__file__)))
    name = "uetchess.exe" if os.name == "nt" else "uetchess"
    return os.path.join(base, "engine", name)


def moveToUci(move):
    text = "abcdefgh"[move.startCol] + str(8 - move.startRow) + "abcdefgh"[move.endCol] + str(8 - move.endRow)
    if move.pawnPromotion:
        text += move.promotedPiece[1].lower()
    return text


def _send(line):
    _process.stdin.write(line + "\n")
    _process.stdin.flush()


def _waitFor(prefix):
    while True:
        line = _process.stdout.readline()
        if not line:
            raise OSError("engine đã thoát")
        if line.startswith(prefix):
            return line.split()


def _start():
    global _process
    flags = getattr(subprocess, "CREATE_NO_WINDOW", 0)
    _process = subprocess.Popen([_enginePath()], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                text=True, creationflags=flags)
    _send("uci")
    _waitFor("uciok")
    _send("setoption name Threads value " + str(THREADS))


def close():
    global _process
    if _process is not None:
        _process.kill()
        _process.wait()
        _process = None


atexit.register(close)


def findBestMove(gs, validMoves):
    """Trả về nước đi tốt nhất trong validMoves, hoặc None nếu không dùng được engine."""
    global _failed
    if _failed or not validMoves:
        return None
    try:
        if _process is None:
            _start()
        if not gs.moveLog or len(gs.moveLog) == 1:
            _send("ucinewgame")
        _send("position startpos moves " + " ".join(moveToUci(m) for m in gs.moveLog))
        _send("go movetime " + str(MOVE_TIME_MS))
        best = _waitFor("bestmove")[1]
    except OSError as error:
        print("Không dùng được engine C++ (" + str(error) + "), chuyển sang minimax Python. "
              "Build engine bằng: make -C engine", file=sys.stderr)
        _failed = True
        close()
        return None
    for move in validMoves:
        if moveToUci(move)[:4] == best[:4]:
            if move.pawnPromotion:
                move.promotedPiece = move.pieceMoved[0] + best[4].upper()
            return move
    return None
