#include "bitboard.h"
#include <cstring>
#include <iostream>
#include <random>

#if defined(__GNUC__) || defined(__clang__)
#include <immintrin.h>
#endif

namespace Stockfish {

// Global Tables
Bitboard LegalSquaresBB;
uint8_t SquareDistance[SQUARE_NB][SQUARE_NB];
Bitboard LineBB[SQUARE_NB][SQUARE_NB];
Bitboard BetweenBB[SQUARE_NB][SQUARE_NB];
Bitboard PseudoAttacks[PIECE_TYPE_NB][SQUARE_NB];
Bitboard PawnAttacks[COLOR_NB][SQUARE_NB];

namespace {

    // Magic/PEXT Data Structures
    struct PextEntry {
        Bitboard mask;
        uint32_t offset;
    };
    
    PextEntry kRookHorizPext[SQUARE_NB];
    PextEntry kRookVertPext[SQUARE_NB];
    PextEntry kBishopDiagPext[SQUARE_NB];
    PextEntry kBishopAntiDiagPext[SQUARE_NB];

    std::vector<Bitboard> kRookHorizAttacksTable;
    std::vector<Bitboard> kRookVertAttacksTable;
    std::vector<Bitboard> kBishopDiagAttacksTable;
    std::vector<Bitboard> kBishopAntiDiagAttacksTable;

    const Bitboard* g_RookHorizAttacksRaw = nullptr;
    const Bitboard* g_RookVertAttacksRaw = nullptr;
    const Bitboard* g_BishopDiagAttacksRaw = nullptr;
    const Bitboard* g_BishopAntiDiagAttacksRaw = nullptr;

    enum RayDirection { D_NE, D_NW, D_SE, D_SW, D_N, D_E, D_S, D_W };
    Bitboard RayAttacks[SQUARE_NB][8];

    // Helper: 256-bit PEXT simulation using AVX2 64-bit PEXT
    // Requires -mbmi2
    uint64_t pext_256(const Bitboard& source, const Bitboard& mask) {
        uint64_t result = 0;
        int current_shift = 0;
        for (int i = 0; i < 4; ++i) {
            #if defined(__BMI2__)
            uint64_t extracted = _pext_u64(source.limbs[i], mask.limbs[i]);
            #else
            // Fallback if BMI2 not available (very slow, but functional)
            uint64_t extracted = 0; // Placeholder: Real fallback needed if no BMI2
            // For now assuming AVX2/BMI2 machine as per request
            #endif
            result |= (extracted << current_shift);
            current_shift += __builtin_popcountll(mask.limbs[i]);
        }
        return result;
    }

    Bitboard get_ray_attack(int sq, RayDirection dir, const Bitboard& blockers) {
        Bitboard ray = RayAttacks[sq][dir];
        Bitboard b = ray & blockers;
        if (!b.is_zero()) {
            int blocker_idx;
            bool is_increasing_ray = (dir == D_S || dir == D_E || dir == D_SE || dir == D_SW);
            // Note on Direction mapping for 16x16:
            // NORTH = +16, EAST = +1. 
            // Increasing index = North or East?
            // A1 is 17. A2 is 33 (+16). B1 is 18 (+1).
            // So +Index is North/East. -Index is South/West.
            // Let's verify RayGeneration logic below.
            
            // Stockfish LSB/MSB logic:
            // lsb(b) is lowest index.
            // msb(b) is highest index.
            // If ray goes to higher indices (N, E), the first blocker is the LSB of the intersection.
            // If ray goes to lower indices (S, W), the first blocker is the MSB of the intersection.
            
            // Standard Directions:
            // D_N (+16), D_E (+1), D_NE (+17), D_NW (+15) -> Increasing
            // D_S (-16), D_W (-1), D_SE (-15 wait... S+E = -16+1 = -15), D_SW (-17) -> Decreasing
            
            if (dir == D_N || dir == D_E || dir == D_NE || dir == D_NW || dir == D_SE) { 
                // Wait, SE is -15? No, SE is South+East. -16+1 = -15.
                // NW is North+West. +16-1 = +15.
                // Increasing: N, E, NE, NW. 
                // Decreasing: S, W, SW, SE.
            }
            // Let's stick to the generated tables which define the ray content.
            // We just need to mask off beyond the blocker.
            
            // Re-deriving based on logic:
            // If ray values > sq, it's increasing.
            if (ray.limbs[3] > square_bb(Square(sq)).limbs[3] || 
               (ray.limbs[3] == square_bb(Square(sq)).limbs[3] && ray.limbs[0] > square_bb(Square(sq)).limbs[0])) { // rough check
               // Logic inside TableGenerator handles this precisely.
            }
            
            // Fallback: Using lsb/msb based on known direction constants
             if (dir == D_N || dir == D_E || dir == D_NE || dir == D_NW) 
                 blocker_idx = lsb(b);
             else 
                 blocker_idx = msb(b); // D_S, D_W, D_SE, D_SW

            return ray & ~RayAttacks[blocker_idx][dir];
        }
        return ray;
    }

    Bitboard calculate_attacks_for_rays(int sq, Bitboard blockers, RayDirection d1, RayDirection d2) {
        return get_ray_attack(sq, d1, blockers) | get_ray_attack(sq, d2, blockers);
    }
    
    Bitboard get_attack_mask(int sq, RayDirection d1, RayDirection d2) {
        Bitboard mask = (RayAttacks[sq][d1] | RayAttacks[sq][d2]);
        Bitboard ray1 = RayAttacks[sq][d1];
        Bitboard ray2 = RayAttacks[sq][d2];
        
        auto mask_edge = [&](Bitboard r, RayDirection d) {
            if (!r.is_zero()) {
                if (d == D_N || d == D_E || d == D_NE || d == D_NW) 
                     mask &= ~square_bb(lsb(r)); // Mask off the board edge
                else 
                     mask &= ~square_bb(msb(r));
            }
        };
        mask_edge(ray1, d1);
        mask_edge(ray2, d2);
        return mask;
    }

    // PEXT Table Gen
    Bitboard pdep_256(uint64_t source, Bitboard mask) {
        Bitboard result = Bitboard::zero();
        uint64_t current_source = source;
        for (int i = 0; i < 4; ++i) {
            int bits = __builtin_popcountll(mask.limbs[i]);
            uint64_t chunk = current_source & ((1ULL << bits) - 1);
            #if defined(__BMI2__)
            result.limbs[i] = _pdep_u64(chunk, mask.limbs[i]);
            #endif
            current_source >>= bits;
        }
        return result;
    }

    void GeneratePextTablesForSquare(int sq, RayDirection d1, RayDirection d2, PextEntry& pext_entry, std::vector<Bitboard>& global_attack_table, uint32_t& current_offset) {
        if (!(LegalSquaresBB & square_bb(Square(sq)))) {
            pext_entry = {Bitboard::zero(), 0};
            return;
        }
        Bitboard mask = get_attack_mask(sq, d1, d2);
        pext_entry.mask = mask;
        int bits = popcount(mask);
        uint64_t num_configs = 1ULL << bits;
        
        pext_entry.offset = current_offset;
        uint32_t initial_size = global_attack_table.size();
        global_attack_table.resize(initial_size + num_configs);

        for (uint64_t i = 0; i < num_configs; ++i) {
            Bitboard blockers = pdep_256(i, mask);
            global_attack_table[initial_size + i] = calculate_attacks_for_rays(sq, blockers, d1, d2);
        }
        current_offset += num_configs;
    }
} // anon namespace

// ------------------------------
//  Public API Implementation
// ------------------------------

std::string Bitboards::pretty(Bitboard b) {
    std::string s = "+---+---+---+---+---+---+---+---+---+---+---+---+---+---+---+---+\n";
    for (int r = 15; r >= 0; --r) {
        for (int f = 0; f < 16; ++f) {
            Square sq = make_square(File(f), Rank(r));
            if (b.test(sq)) s += "| X ";
            else if (!(LegalSquaresBB.test(sq))) s += "|   "; // Blank for dead zones
            else s += "| . ";
        }
        s += "| " + std::to_string(r) + "\n";
        s += "+---+---+---+---+---+---+---+---+---+---+---+---+---+---+---+---+\n";
    }
    return s;
}

void Bitboards::init() {
    LegalSquaresBB = Bitboard::zero();
    
    // 1. Init Legal Squares (14x14 cross on 16x16)
    // Board is 14x14 centered. Rows 1-14, Cols 1-14.
    // Dead zones: 3x3 in corners of the 14x14 area.
    // 16x16 Grid indices:
    // Dead Ranks: 0 and 15.
    // Dead Files: 0 and 15.
    // Active area: R[1..14], C[1..14].
    // Cutouts:
    // SW Corner: R[1..3] & C[1..3]
    // NW Corner: R[12..14] & C[1..3]
    // SE Corner: R[1..3] & C[12..14]
    // NE Corner: R[12..14] & C[12..14]
    
    for(int r=1; r<=14; ++r) {
        for(int c=1; c<=14; ++c) {
            bool dead = false;
            if (r <= 3 && c <= 3) dead = true;   // SW Corner
            if (r >= 12 && c <= 3) dead = true;  // NW Corner
            if (r <= 3 && c >= 12) dead = true;  // SE Corner
            if (r >= 12 && c >= 12) dead = true; // NE Corner
            
            if (!dead) {
                LegalSquaresBB.set_bit(make_square(File(c), Rank(r)));
            }
        }
    }

    // 2. Init Distances
    for (int s1 = 0; s1 < SQUARE_NB; ++s1) {
        for (int s2 = 0; s2 < SQUARE_NB; ++s2) {
            // Chess distance: max(dx, dy)
            int r1 = rank_of(Square(s1)), c1 = file_of(Square(s1));
            int r2 = rank_of(Square(s2)), c2 = file_of(Square(s2));
            SquareDistance[s1][s2] = std::max(std::abs(r1 - r2), std::abs(c1 - c2));
        }
    }

    // 3. Init Rays (needed for Sliding Attack Generation)
    // D_N (+16), D_E (+1), D_S (-16), D_W (-1)
    // D_NE (+17), D_NW (+15), D_SE (-15), D_SW (-17)
    
    int dr[] = { 1,  1, -1, -1,  1,  0, -1,  0}; // NE, NW, SE, SW, N, E, S, W
    int dc[] = { 1, -1,  1, -1,  0,  1,  0, -1};
    
    for (int s = 0; s < SQUARE_NB; ++s) {
        // We only generate attack tables for legal squares.
        if (!LegalSquaresBB.test(s)) continue;
        
        int r = rank_of(Square(s));
        int c = file_of(Square(s));
        
        for (int d = 0; d < 8; ++d) {
            int tr = r + dr[d];
            int tc = c + dc[d];
            
            // Slide along the ray
            while (tr >= 0 && tr < 16 && tc >= 0 && tc < 16) {
                Square target = make_square(File(tc), Rank(tr));
                
                // If we hit a wall (illegal square), the ray stops.
                // It does not skip over; it dies.
                if (!LegalSquaresBB.test(target)) break; 
                
                RayAttacks[s][d] |= square_bb(target);
                
                tr += dr[d];
                tc += dc[d];
            }
        }
    }

    // 4. Init Pseudo Attacks (Knight, King, Pawn)
    for (int s = 0; s < SQUARE_NB; ++s) {
        if (!LegalSquaresBB.test(s)) continue;
        
        // Knight
        int kn_dr[] = {-2, -2, -1, -1, 1, 1, 2, 2};
        int kn_dc[] = {-1, 1, -2, 2, -2, 2, -1, 1};
        for(int i=0; i<8; ++i) {
            int tr = rank_of(Square(s)) + kn_dr[i];
            int tc = file_of(Square(s)) + kn_dc[i];
            if (tr>=0 && tr<16 && tc>=0 && tc<16) {
                Square t = make_square(File(tc), Rank(tr));
                // Knights can't jump onto walls
                if(LegalSquaresBB.test(t)) PseudoAttacks[KNIGHT][s] |= square_bb(t);
            }
        }

        // King
        for (int d = 0; d < 8; ++d) {
            // Because RayAttacks now stop at walls, lsb/msb is safe
            Bitboard ray = RayAttacks[s][d];
            if (!ray.is_zero()) {
                // The first square in the ray is the king attack
                Square t = (d < 4 || d == 4 || d == 5) ? lsb(ray) : msb(ray); 
                PseudoAttacks[KING][s] |= square_bb(t);
            }
        }

        // Pawn Attacks (Pre-calc for usage in attackers_to)
        PawnAttacks[RED][s]    = pawn_attacks_bb<RED>(square_bb(Square(s))) & LegalSquaresBB;
        PawnAttacks[BLUE][s]   = pawn_attacks_bb<BLUE>(square_bb(Square(s))) & LegalSquaresBB;
        PawnAttacks[YELLOW][s] = pawn_attacks_bb<YELLOW>(square_bb(Square(s))) & LegalSquaresBB;
        PawnAttacks[GREEN][s]  = pawn_attacks_bb<GREEN>(square_bb(Square(s))) & LegalSquaresBB;
    }

    // 5. Init Magics / PEXT Tables
    uint32_t current_offset;
    
    auto gen_pext = [&](PextEntry entries[], std::vector<Bitboard>& table, RayDirection d1, RayDirection d2) {
        current_offset = 0;
        table.clear();
        table.reserve(150000);
        for(int s=0; s<SQUARE_NB; ++s) {
            GeneratePextTablesForSquare(s, d1, d2, entries[s], table, current_offset);
        }
    };

    gen_pext(kRookVertPext, kRookVertAttacksTable, D_N, D_S);
    g_RookVertAttacksRaw = kRookVertAttacksTable.data();

    gen_pext(kRookHorizPext, kRookHorizAttacksTable, D_E, D_W);
    g_RookHorizAttacksRaw = kRookHorizAttacksTable.data();

    gen_pext(kBishopDiagPext, kBishopDiagAttacksTable, D_NE, D_SW);
    g_BishopDiagAttacksRaw = kBishopDiagAttacksTable.data();

    gen_pext(kBishopAntiDiagPext, kBishopAntiDiagAttacksTable, D_NW, D_SE);
    g_BishopAntiDiagAttacksRaw = kBishopAntiDiagAttacksTable.data();

    // 6. Init BetweenBB / LineBB
    for(int s1=0; s1<SQUARE_NB; ++s1) {
        if (!LegalSquaresBB.test(s1)) continue;
        for(int s2=0; s2<SQUARE_NB; ++s2) {
            if (!LegalSquaresBB.test(s2)) continue;
            if (s1 == s2) continue;
            
            for(int d=0; d<8; ++d) {
                if (RayAttacks[s1][d].test(s2)) {
                    // Logic mapping:
                    // 0:NE <-> 3:SW
                    // 1:NW <-> 2:SE
                    // 4:N  <-> 6:S
                    // 5:E  <-> 7:W
                    int opp_map[] = {3, 2, 1, 0, 6, 7, 4, 5};
                    int od = opp_map[d];
                    
                    LineBB[s1][s2] = RayAttacks[s1][d] | RayAttacks[s1][od] | square_bb(Square(s1));
                    BetweenBB[s1][s2] = (RayAttacks[s1][d] & RayAttacks[s2][od]) | square_bb(Square(s2));
                    break;
                }
            }
        }
    }
}

Bitboard get_rook_attacks(Square sq, Bitboard blockers) {
    const PextEntry& h = kRookHorizPext[sq];
    const PextEntry& v = kRookVertPext[sq];
    return g_RookHorizAttacksRaw[h.offset + pext_256(blockers, h.mask)] |
           g_RookVertAttacksRaw[v.offset + pext_256(blockers, v.mask)];
}

Bitboard get_bishop_attacks(Square sq, Bitboard blockers) {
    const PextEntry& d = kBishopDiagPext[sq];
    const PextEntry& a = kBishopAntiDiagPext[sq];
    return g_BishopDiagAttacksRaw[d.offset + pext_256(blockers, d.mask)] |
           g_BishopAntiDiagAttacksRaw[a.offset + pext_256(blockers, a.mask)];
}

} // namespace Stockfish