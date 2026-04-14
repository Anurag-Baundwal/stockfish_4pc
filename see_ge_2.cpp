// Tests if the SEE (Static Exchange Evaluation)
// value of move is greater or equal to the given threshold. We'll use an
// algorithm similar to alpha-beta pruning with a null window.
bool Position::see_ge_2(Move m, int threshold) const {
    assert(m.is_ok());

    // Only deal with normal moves, assume others pass a simple SEE
    if (m.type_of() != NORMAL)
        return VALUE_ZERO >= threshold;

    Square from   = m.from_sq();
    Square to     = m.to_sq();
    Piece  pc     = piece_on(from);
    Piece  target = piece_on(to);

    // 4PC: Capturing an enemy king wins the game immediately, so it's always a winning exchange.
    if (target != NO_PIECE && type_of(target) == KING)
        return true;

    // Initial gain and early exit if the move is winning or safe.
    int swap = PieceValue[target] - threshold;
    if (swap < 0)
        return false;

    swap = PieceValue[pc] - swap;
    if (swap <= 0)
        return true;

    // Initialize occupied bitboard and attackers. 'to' is XORed to simulate 
    // the removal of the captured piece, which may lift pins.
    Bitboard occupied  = pieces() ^ from ^ to;
    Bitboard attackers = attackers_to(to, occupied);
    Color    stm       = color_of(pc);
    int      res       = 1;
    
    // Hoist variables outside the loop matching Stockfish's optimization
    Bitboard stmAttackers, bb;

    while (true) {
        attackers &= occupied;

        // 1. FAST PATH: Does the enemy team have *any* attackers at all?
        Team enemyTeam = ~team_of(stm);
        Bitboard enemyAttackers = attackers & pieces(enemyTeam);
        
        if (!enemyAttackers)
            break; // No enemies can recapture. Exchange stops here.

        // 2. DETERMINE NEXT ATTACKER WITHOUT LOOPS:
        // Enemy 1 is directly to the left. Enemy 2 is directly to the right.
        Color e1 = Color((stm + 1) & 3); // Equivalent to (stm + 1) % 4
        stmAttackers = enemyAttackers & pieces(e1);

        // Check pins for Enemy 1
        if (stmAttackers && (pinners(e1) & occupied)) {
            stmAttackers &= ~blockers_for_king(e1);
        }

        // If Enemy 1 has valid attackers, it is their turn.
        if (stmAttackers) {
            stm = e1;
        } else {
            // Otherwise, it falls to Enemy 2.
            Color e2 = Color((stm + 3) & 3); // Equivalent to (stm + 3) % 4
            stmAttackers = enemyAttackers & pieces(e2);
            
            if (stmAttackers && (pinners(e2) & occupied)) {
                stmAttackers &= ~blockers_for_king(e2);
            }
            
            // If neither enemy can recapture (e.g. pinned), break.
            if (stmAttackers) {
                stm = e2;
            } else {
                break;
            }
        }

        res ^= 1;

        // 3. Locate and remove the least valuable attacker (Stockfish identical)
        if ((bb = stmAttackers & pieces(PAWN))) {
            if ((swap = PawnValueMg - swap) < res) break;
            occupied ^= least_significant_square_bb(bb);
            attackers |= attacks_bb<BISHOP>(to, occupied) & (pieces(BISHOP) | pieces(QUEEN));
        }
        else if ((bb = stmAttackers & pieces(KNIGHT))) {
            if ((swap = KnightValueMg - swap) < res) break;
            occupied ^= least_significant_square_bb(bb);
        }
        else if ((bb = stmAttackers & pieces(BISHOP))) {
            if ((swap = BishopValueMg - swap) < res) break;
            occupied ^= least_significant_square_bb(bb);
            attackers |= attacks_bb<BISHOP>(to, occupied) & (pieces(BISHOP) | pieces(QUEEN));
        }
        else if ((bb = stmAttackers & pieces(ROOK))) {
            if ((swap = RookValueMg - swap) < res) break;
            occupied ^= least_significant_square_bb(bb);
            attackers |= attacks_bb<ROOK>(to, occupied) & (pieces(ROOK) | pieces(QUEEN));
        }
        else if ((bb = stmAttackers & pieces(QUEEN))) {
            swap = QueenValueMg - swap;
            assert(swap >= res);
            occupied ^= least_significant_square_bb(bb);
            attackers |= (attacks_bb<BISHOP>(to, occupied) & (pieces(BISHOP) | pieces(QUEEN)))
                       | (attacks_bb<ROOK>(to, occupied) & (pieces(ROOK) | pieces(QUEEN)));
        }
        else { // KING
            // If we "capture" with the king but the opponent team still has attackers,
            // the king would be moving into check, which is illegal. Reverse the result.
            if (attackers & pieces(~team_of(stm)))
                return res ^ 1;
            return res;
        }
    }

    return bool(res);
}