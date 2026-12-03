#include "ri_vpw2import.h"
#include "ri_images.h"
#include "ri_json.h"
#include "ri_wmimport.h"
#include "ri_wmmoves.h"
#include <algorithm>
#include <cctype>
#include <set>

namespace ri {

static std::string hexs(const Bytes& b) {
    std::string s;
    for (uint8_t x : b) s += strf("%02x", x);
    return s;
}

static std::string clean_vpw2_name(const uint8_t* p, size_t n) {
    std::string out;
    for (size_t i = 0; i < n; i++) {
        // Strip Shift-JIS quotation marker 0x81 0x68 (” in Freem Edition)
        if (p[i] == 0x81 && i + 1 < n && p[i + 1] == 0x68) {
            i++;
            continue;
        }
        if (p[i] >= 0x20 && p[i] < 0x7F) out += (char)p[i];
    }
    size_t a = out.find_first_not_of(" \t\r\n");
    size_t b = out.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? std::string() : out.substr(a, b - a + 1);
}

static std::string make_sid(const std::string& name, int k, std::set<std::string>& used) {
    std::string s;
    for (unsigned char c : name) {
        if (std::isalnum(c)) s += (char)std::tolower(c);
        else if ((c == ' ' || c == '-' || c == '_') && !s.empty() && s.back() != '_') s += '_';
    }
    while (!s.empty() && s.back() == '_') s.pop_back();
    if (s.empty()) s = strf("vpw2_%03d", k);
    std::string base = s;
    int n = 2;
    while (!used.insert(s).second) s = strf("%s_%d", base.c_str(), n++);
    return s;
}

std::vector<std::string> vpw2_freem_folders(Roms& R, const fs::path& ri_data_dir, const fs::path& out) {
    auto rom = R.rom("vpw2_freem");
    if (!rom) fail("the VPW2 Freem Edition ROM isn't there");
    if (!R.rom("nomercy")) fail("the No Mercy ROM isn't there");

    const RomFiles& vpw2 = *R.files("vpw2_freem");
    const RomFiles& nm = *R.files("nomercy");
    const Bytes& f5 = vpw2(5);

    Bytes van = make_image("van_sel", ri_data_dir / "loadmaps", R);
    auto base_looks = nm_base_looks(van, nm, 1);
    MkRosterBase mk(R, ri_data_dir);
    std::string default_moveset = hexs(mk.van_set(1));

    std::vector<std::string> made;
    std::set<std::string> used_sids;
    const uint32_t ROSTER_OFF = 0x3FBE4;

    for (int k = 0; k < 200; k++) {
        size_t pos = ROSTER_OFF + (size_t)k * 20;
        if (pos + 20 > rom->size()) break;
        const uint8_t* rec = rom->data() + pos;
        uint16_t wid = be16(rec);
        uint16_t nidx = be16(rec + 2);
        if (wid == 0 || (wid >> 8) > 0x20) break;

        std::string name;
        if ((size_t)nidx * 2 + 1 < f5.size()) {
            uint16_t off = be16(f5, (size_t)nidx * 2);
            if (off < f5.size()) {
                size_t end = off;
                while (end < f5.size() && f5[end] != 0) end++;
                name = clean_vpw2_name(f5.data() + off, end - off);
            }
        }
        if (name.empty()) name = strf("VPW2 Wrestler %d", k + 1);

        std::string sid = make_sid(name, k, used_sids);
        int height = std::min<int>(35, rec[6]);
        int weight = rec[7] < 100 ? (int)rec[7] + 150 : (int)rec[7];

        ojson looks = ojson::array();
        for (int c = 0; c < 4; c++) looks.push_back(base_looks[c]);

        ojson w = ojson::object();
        w["about"] = name + " from Virtual Pro-Wrestling 2: Freem Edition (Stage 1 roster import).";
        w["id"] = strf("0x%04X", 0x0500 + k);
        w["name"] = name.substr(0, 20);
        w["short_name"] = name.substr(0, 10);
        w["nick"] = nullptr;
        w["height"] = height;
        w["weight"] = weight;
        w["based_on"] = "stone_cold";
        w["size"] = 128;
        w["looks"] = looks;
        w["moveset"] = default_moveset;
        w["class"] = "wrestler";

        ojson s = ojson::object();
        s["game"] = "Virtual Pro-Wrestling 2: Freem Edition";
        s["roster_index"] = k;
        s["game_id"] = strf("0x%04X", wid);
        s["abilities_file"] = strf("0x%04X", be16(rec + 10));
        s["moves_file"] = strf("0x%04X", be16(rec + 12));
        w["source"] = s;

        fs::path d = out / sid;
        fs::create_directories(d);
        write_new_file(d / "wrestler.json", py_dumps(w, PyDump{ 1 }));
        made.push_back(sid);
    }
    return made;
}

}  // namespace ri