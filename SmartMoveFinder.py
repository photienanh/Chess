import random
from ChessEngine import Move
import Evalute
import EngineClient

pieceScore = {"K": 0, "Q": 10, "R": 5, "B": 3, "N": 3, "p": 1}
CHECKMATE = Evalute.CHECKMATE
STALEMATE = Evalute.STALEMATE # >0 => white win : <0 black win
DEPTH = 4
global nextMove


def findRandomMove(validMoves):
    return validMoves[random.randint(0, len(validMoves)-1)]

# Dùng engine C++ (mạng học bằng tự chơi); nếu chưa build được thì quay về minimax Python.
def findBestMove(gs, validMoves):
    move = EngineClient.findBestMove(gs, validMoves)
    if move is None:
        move = findBestMinimaxMove(gs, validMoves)
    return move if move is not None else findRandomMove(validMoves)

# Xét nước phong cấp và ăn quân giá trị cao trước để alpha-beta cắt được nhiều hơn.
def orderMoves(moves):
    return sorted(moves, key=lambda m: (10 if m.pawnPromotion else 0) +
                  (0 if m.pieceCaptured == "--" else 10 * pieceScore[m.pieceCaptured[1]] - pieceScore[m.pieceMoved[1]] + 10),
                  reverse=True)

def findBestMinimaxMove(gs, validMoves):
    global nextMove
    nextMove = None
    random.shuffle(validMoves)
    findMiniMaxScore(gs, validMoves, DEPTH, -CHECKMATE, CHECKMATE, True if gs.whiteToMove else False)      
    return nextMove

def findMiniMaxScore(gs, validMoves, depth, alpha, beta, turnMutiplayer):
    global nextMove
    # getValidMoves() vừa cập nhật checkMate/staleMate cho thế này: hết ván thì chấm điểm ngay
    if depth == 0 or (depth != DEPTH and (gs.checkMate or gs.staleMate)):
        return Evalute.evaluate_board(gs)
    if turnMutiplayer:
        maxScore = -CHECKMATE
        for move in orderMoves(validMoves):
            gs.makeMove(move)
            nextValidMoves = gs.getValidMoves()
            score = findMiniMaxScore(gs, nextValidMoves, depth-1, alpha, beta, False)
            if score > maxScore:
                maxScore = score
                if depth == DEPTH:
                    nextMove = move
            alpha = max(alpha, score)
            gs.undoMove()
            if beta <= alpha:
                break
        return maxScore
    else:
        minScore = CHECKMATE
        for move in orderMoves(validMoves):
            gs.makeMove(move)
            nextValidMoves = gs.getValidMoves()
            score = findMiniMaxScore(gs, nextValidMoves, depth-1, alpha, beta, True)
            if score < minScore:
                minScore = score
                if depth == DEPTH:
                    nextMove = move
            gs.undoMove()
            beta = min(beta, score)
            if beta <= alpha:
                break
            
        return minScore
