// Creature Shock level graph: parses _LEVn.B32 (the QTE node graph) + LEVELn.POS
// (the segment byte-offset table into LEVELn.DAT). Model is byte-verified against
// SHOCK.LE (run_level_qte@0x124d4, qte_node_active_zones@0x11168).
//
//   .POS = 0x400 u32: [0]=0xffffffff sentinel, [i]=byte offset of segment i in .DAT.
//   .B32 = flat array of 8-byte entries {u16 op, u16 param, i32 operand}, grouped
//          into nodes; a node ends at an op==0 entry.
//     op high byte = family: 0x00 control/term, 0x01 zone, 0x02 params,
//                            0x03 fight action, 0x06 explore nav.
//     zone entry (0x01xx): low byte = zone bit (OR'd into the active mask),
//                          param = .POS segment to play, operand = branch-target node.
//     operand as a node link = byte offset into the .B32; 0xffff = RETURN/terminal.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

class Level {
public:
    struct Entry {
        uint16_t op;
        uint16_t param;
        int32_t operand;
        int family() const { return op >> 8; }
        bool isTerminator() const { return op == 0; }
        bool isZone() const { return (op >> 8) == 1; }
    };

    bool load(const std::string& b32Path, const std::string& posPath);

    // .POS: segment index -> byte offset into LEVELn.DAT (0xffffffff = none/sentinel).
    int posCount() const { return (int)pos_.size(); }
    uint32_t segOffset(int idx) const {
        return (idx >= 0 && idx < (int)pos_.size()) ? pos_[idx] : 0xffffffffu;
    }

    // .B32 raw size / entry access at a byte offset.
    size_t size() const { return b32_.size(); }
    bool valid(uint32_t off) const { return (size_t)off + 8 <= b32_.size(); }
    Entry at(uint32_t off) const;

    // OR of the low byte of every 0x01xx zone entry in the node at nodeOff
    // (walking to the op==0 terminator) = the active hit-zone mask.
    uint32_t activeZones(uint32_t nodeOff) const;

    // Map a crosshair (x,y) to a hit-zone code, gated by the node's active mask.
    // Verbatim port of qte_classify_zone@0x10f80 (SHOCK.LE). Screen is partitioned
    // x{0x14,0x50,0xa0,0xef,300}, y{9,0xbf}; returns 0x101/0x102/0x104/0x108/0x110/
    // 0x120/0x140 or 0 (no hit). A fired shot "hits the target" when this returns a
    // zone that the current node declares active AND carries a branch target.
    static uint32_t classifyZone(int x, int y, uint32_t activeMask);

    // Human-readable graph dump (cross-checks the parser against the Python crack).
    void dump(int maxFightNodes = 24) const;

private:
    std::vector<uint8_t> b32_;
    std::vector<uint32_t> pos_;
};
