#pragma once

// =====================================================================
//  ShopTree.h — SHOP のスキルツリーの「形」（どこに何を置くか・どれとどれをつなぐか）   src/ShopTree.h
//
//  ■ 画面の作り（描き方・操作は ShopScene.cpp）
//    真ん中に Cube。そのまわりに「ディレクトリ」（scores/ のフォルダ＝曲のジャンル）が最大 6 つ、6 方向に並ぶ。
//    7 つ目からは次のページ（Cube の横の矢印で移る）。
//    ディレクトリから外へ向かって、ノード（曲・ノーツスキン・レーン・ノーツ音）が枝分かれしていく。
//    ・ノードはハニカム（六角形のマス）の上に置く
//    ・ノードには「親」（線でつながる、1 つ Cube 寄りのノード。ディレクトリそのものも親になれる）がある。
//      親を持っている（買った）と、そのノードが買えるようになる
//
//  ■ マス（六角形）の番号：axial 座標 (q, r)。とがった頭（pointy-top）の六角形
//      画面の位置 x = S × √3 × (q + r / 2)、y = S × 1.5 × r（S = マスの大きさ HEX_SIZE）
//      6 方向 HEX_DIR：0 = 右、1 = 右上、2 = 左上、3 = 左、4 = 左下、5 = 右下
//    ディレクトリ k（ページの中の番号 0〜5）の根っこ（ディレクトリのノード）は、Cube から方向 k へ ROOT_DIST マス
//
//  ■ 保存：shop_tree.json（ゲームのフォルダ）。開発者モード（SHOP で F12）で動かすと書きかわる
//    { "version": 1,
//      "dirs": { "フォルダの名前": [ {"id": "song:フォルダ/曲.json", "q": 1, "r": 0, "parent": "root"}, ... ],
//                "__other__":    [ {"id": "skin:hologram", ...} ] } }
//    ・q・r は「方向 0（右）に置いたときの、根っこからの位置」で書く。ディレクトリが別の方向（ページの別の場所）に
//      移っても、木の形がそのまま回って付いていく（六角形のマスは 60° ずつ回してもマスの上に乗る）
//    ・parent は "root"（ディレクトリ）か、ほかのノードの id
//    ・書いていない曲は、自分のフォルダのディレクトリに、自動で並べる（あいているマスへ。親は Cube 寄りの隣）
//    ・書いていないノーツスキン・レーン・ノーツ音は「その他」のディレクトリ（__other__）に自動で並べる。
//      開発者モードで、好きなジャンルのノードを親にすると、そのジャンルへ移る
//
//  ■ ノードの id："song:フォルダ/曲.json"・"skin:id"・"lane:id"・"sound:id"・ディレクトリは "root:フォルダ"
// =====================================================================

#include "GameCommon.h"
#include "ShopData.h"
#include <nlohmann/json.hpp>
#include <array>
#include <cmath>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace shoptree{

inline constexpr const char* TREE_PATH       = "shop_tree.json";
inline constexpr const char* OTHER_DIR       = "__other__";       // ジャンルに入れていない品物のディレクトリ
inline constexpr const char* OTHER_DIR_NAME  = "その他";
inline constexpr int    DIRS_PER_PAGE = 6;       // 1 ページに出すディレクトリの数
inline constexpr int    ROOT_DIST     = 3;       // Cube から根っこまでのマスの数
inline constexpr float  HEX_SIZE      = 78.0f;   // マスの大きさ（中心から角まで, px。ズーム 1 のとき）
inline constexpr float  CONE_DEG      = 29.5f;   // 自動で並べるとき、根っこから外へ向かって左右に何度まで使うか（隣のディレクトリと重ならないように 30° 未満）

// ===== 六角形のマス =====
struct Hex{
    int q = 0, r = 0;
    bool operator==(const Hex& o) const{ return q == o.q && r == o.r; }
    bool operator!=(const Hex& o) const{ return !(*this == o); }
    bool operator<(const Hex& o) const{ return q != o.q ? q < o.q : r < o.r; }
    Hex operator+(const Hex& o) const{ return {q + o.q, r + o.r}; }
    Hex operator-(const Hex& o) const{ return {q - o.q, r - o.r}; }
};
inline constexpr int HEX_DIR[6][2] = {{1, 0}, {1, -1}, {0, -1}, {-1, 0}, {-1, 1}, {0, 1}};
inline Hex hexDir(int k){ k = ((k % 6) + 6) % 6; return {HEX_DIR[k][0], HEX_DIR[k][1]}; }
inline int hexDist(const Hex& h){ return (std::abs(h.q) + std::abs(h.r) + std::abs(h.q + h.r)) / 2; }
// 60° × k 回す（方向 0 → 方向 k になる向き）
inline Hex hexRotate(Hex h, int k){
    k = ((k % 6) + 6) % 6;
    for(int i = 0; i < k; i++) h = Hex{h.q + h.r, -h.q};
    return h;
}
// マスの真ん中の位置（Cube を (0, 0) とした px。ズーム 1）
inline void hexToPixel(const Hex& h, float& x, float& y){
    x = HEX_SIZE * 1.7320508f * (h.q + h.r * 0.5f);
    y = HEX_SIZE * 1.5f * h.r;
}
// 位置 → 一番近いマス
inline Hex pixelToHex(float x, float y){
    const double q = (x * 0.57735026919 - y / 3.0) / HEX_SIZE;   // √3/3 · x − y/3
    const double r = (y * 2.0 / 3.0) / HEX_SIZE;
    double cx = q, cz = r, cy = -cx - cz;
    double rx = std::round(cx), ry = std::round(cy), rz = std::round(cz);
    const double dx = std::fabs(rx - cx), dy = std::fabs(ry - cy), dz = std::fabs(rz - cz);
    if(dx > dy && dx > dz) rx = -ry - rz;
    else if(dy > dz)       ry = -rx - rz;
    else                   rz = -rx - ry;
    return {static_cast<int>(rx), static_cast<int>(rz)};
}

// ===== ノード =====
enum class NodeType{ Root, Song, Item };
struct TreeNode{
    std::string id;
    NodeType    type = NodeType::Item;
    std::string folder;              // Song：曲のフォルダ / Root：ディレクトリの名前（フォルダ or __other__）
    int         song = -1;           // Song：catalog.songs[folder] の番号
    ShopKind    kind = ShopKind::Skin;
    int         item = -1;           // Item：catalog.goods[kind] の番号
    Hex         cell;                // 置いてあるマス（ページの中の位置）
    std::string parent;              // 親の id（Root は空）
    int         dir = -1;            // どのディレクトリの木に入っているか（dirs の番号）
};
struct TreeDir{
    std::string key;                 // フォルダの名前 or __other__
    std::string name;                // 画面に出す名前
    int  page = 0, slot = 0;         // 何ページ目の、何番目の方向か
    Hex  root;                       // 根っこのマス
    int  rootNode = -1;              // 根っこのノードの番号
};
struct TreeModel{
    std::vector<TreeDir>  dirs;
    std::vector<TreeNode> nodes;
    std::map<std::string, int> byId;
    int pages = 1;

    int find(const std::string& id) const{
        auto it = byId.find(id);
        return it == byId.end() ? -1 : it->second;
    }
    // そのページで、マスに置いてあるノード（無ければ −1）
    int nodeAt(int page, const Hex& h) const{
        for(int i = 0; i < static_cast<int>(nodes.size()); i++){
            const TreeNode& n = nodes[i];
            if(n.dir >= 0 && dirs[n.dir].page == page && n.cell == h) return i;
        }
        return -1;
    }
    // a が b の子孫か（b から親をたどって a に着くか。親を付け替えるとき、輪にならないように）
    bool isDescendant(int a, int b) const{
        int cur = a;
        for(int guard = 0; guard < 4096 && cur >= 0; guard++){
            if(cur == b) return true;
            cur = find(nodes[cur].parent);
        }
        return false;
    }
    // 親をたどって、どのディレクトリの木か決め直す（開発者モードで親を付け替えたあと）
    void relink(){
        for(int i = 0; i < static_cast<int>(nodes.size()); i++){
            if(nodes[i].type == NodeType::Root) continue;
            int cur = find(nodes[i].parent), guard = 0;
            while(cur >= 0 && nodes[cur].type != NodeType::Root && guard++ < 4096) cur = find(nodes[cur].parent);
            nodes[i].dir = (cur >= 0) ? nodes[cur].dir : -1;
        }
    }
};

inline std::string kindKey(ShopKind k){ return SHOP_KIND_KEYS[static_cast<int>(k)]; }
inline std::string rootId(const std::string& key){ return "root:" + key; }

// 自動で並べるときに使うマス（根っこからの位置。方向 0 = 右へ向かう扇形の中を、近い順・真ん中に近い順）
inline const std::vector<Hex>& coneCells(){
    static std::vector<Hex> cells;
    if(!cells.empty()) return cells;
    struct C{ Hex h; int d; float ang; };
    std::vector<C> list;
    for(int q = -1; q <= 40; q++){
        for(int r = -40; r <= 40; r++){
            const Hex h{q, r};
            const int d = hexDist(h);
            if(d < 1 || d > 24) continue;
            float x, y;
            hexToPixel(h, x, y);
            const float ang = std::fabs(std::atan2(y, x)) * 57.29578f;
            if(ang > CONE_DEG) continue;
            list.push_back({h, d, ang});
        }
    }
    std::sort(list.begin(), list.end(), [](const C& a, const C& b){
        if(a.d != b.d) return a.d < b.d;
        if(std::fabs(a.ang - b.ang) > 0.01f) return a.ang < b.ang;
        return a.h.r < b.h.r;
    });
    for(const C& c : list) cells.push_back(c.h);
    return cells;
}

// ===== 作る =====
//   saved：shop_tree.json の中身（読めなければ空）
inline TreeModel buildTree(const ShopCatalog& cat, const nlohmann::json& saved){
    TreeModel m;
    const nlohmann::json dirsJ = (saved.is_object() && saved.contains("dirs") && saved["dirs"].is_object()) ? saved["dirs"] : nlohmann::json::object();

    // --- 置く物の一覧 ---
    struct Member{ std::string id; NodeType type; std::string folder; int song = -1; ShopKind kind = ShopKind::Skin; int item = -1; std::string home; };
    std::vector<Member> members;
    std::map<std::string, int> memberOf;
    const auto& music = cat.goods[static_cast<int>(ShopKind::Music)];
    for(const ShopItem& g : music){
        auto it = cat.songs.find(g.id);
        if(it == cat.songs.end()) continue;
        for(int s = 0; s < static_cast<int>(it->second.size()); s++){
            Member mb{"song:" + it->second[s].id, NodeType::Song, g.id, s, ShopKind::Music, -1, g.id};
            memberOf[mb.id] = static_cast<int>(members.size());
            members.push_back(mb);
        }
    }
    for(int k = 1; k < SHOP_KIND_COUNT; k++){
        const auto& goods = cat.goods[k];
        for(int i = 0; i < static_cast<int>(goods.size()); i++){
            Member mb{kindKey(static_cast<ShopKind>(k)) + ":" + goods[i].id, NodeType::Item, std::string(), -1, static_cast<ShopKind>(k), i, OTHER_DIR};
            memberOf[mb.id] = static_cast<int>(members.size());
            members.push_back(mb);
        }
    }

    // --- 保存されている置き方：どのディレクトリに、どの順で ---
    std::map<std::string, std::vector<std::pair<int, nlohmann::json>>> listed;   // ディレクトリ → (members の番号, 保存の中身)
    std::set<int> used;
    for(auto it = dirsJ.begin(); it != dirsJ.end(); ++it){
        if(!it.value().is_array()) continue;
        for(const auto& e : it.value()){
            if(!e.is_object()) continue;
            auto mo = memberOf.find(e.value("id", std::string()));
            if(mo == memberOf.end() || used.count(mo->second)) continue;
            used.insert(mo->second);
            listed[it.key()].push_back({mo->second, e});
        }
    }
    for(int i = 0; i < static_cast<int>(members.size()); i++){
        if(used.count(i)) continue;
        listed[members[i].home].push_back({i, nlohmann::json::object()});   // 書いていない物は、元のディレクトリの最後へ
    }

    // --- ディレクトリ（ジャンルの順。その他は最後。中身の無いディレクトリは出さない）---
    std::vector<std::string> dirKeys;
    for(const ShopItem& g : music) if(listed.count(g.id) && !listed[g.id].empty()) dirKeys.push_back(g.id);
    for(auto& [key, list] : listed){
        if(list.empty() || key == OTHER_DIR) continue;
        if(std::find(dirKeys.begin(), dirKeys.end(), key) == dirKeys.end()) dirKeys.push_back(key);   // 消えたフォルダの名前に入れていた物
    }
    if(listed.count(OTHER_DIR) && !listed[OTHER_DIR].empty()) dirKeys.push_back(OTHER_DIR);

    for(int d = 0; d < static_cast<int>(dirKeys.size()); d++){
        TreeDir td;
        td.key = dirKeys[d];
        td.name = td.key;
        for(const ShopItem& g : music) if(g.id == td.key) td.name = g.name;
        if(td.key == OTHER_DIR) td.name = OTHER_DIR_NAME;
        td.page = d / DIRS_PER_PAGE;
        td.slot = d % DIRS_PER_PAGE;
        const Hex dir = hexDir(td.slot);
        td.root = Hex{dir.q * ROOT_DIST, dir.r * ROOT_DIST};
        TreeNode root;
        root.id = rootId(td.key);
        root.type = NodeType::Root;
        root.folder = td.key;
        root.cell = td.root;
        root.dir = d;
        td.rootNode = static_cast<int>(m.nodes.size());
        m.byId[root.id] = td.rootNode;
        m.nodes.push_back(root);
        m.dirs.push_back(td);
    }
    m.pages = std::max(1, (static_cast<int>(m.dirs.size()) + DIRS_PER_PAGE - 1) / DIRS_PER_PAGE);

    // --- ノードを置く ---
    //   ページごとに、使っているマス（Cube のまわりと、根っこも入れておく）
    std::map<int, std::set<Hex>> occupied;
    for(const TreeDir& td : m.dirs){
        auto& occ = occupied[td.page];
        occ.insert(td.root);
        occ.insert(Hex{0, 0});
        for(int k = 0; k < 6; k++) occ.insert(hexDir(k));   // Cube のまわり 1 マスは空けておく（枠が回る所）
    }
    struct Pending{ int node; nlohmann::json e; };
    std::vector<Pending> autoPlace;
    for(int d = 0; d < static_cast<int>(m.dirs.size()); d++){
        TreeDir& td = m.dirs[d];
        auto& occ = occupied[td.page];
        for(const auto& [mi, e] : listed[td.key]){
            const Member& mb = members[mi];
            TreeNode n;
            n.id = mb.id;
            n.type = mb.type;
            n.folder = mb.folder;
            n.song = mb.song;
            n.kind = mb.kind;
            n.item = mb.item;
            n.dir = d;
            const int idx = static_cast<int>(m.nodes.size());
            m.byId[n.id] = idx;
            m.nodes.push_back(n);
            bool placed = false;
            if(e.contains("q") && e.contains("r") && e["q"].is_number_integer() && e["r"].is_number_integer()){
                const Hex rel{e["q"].get<int>(), e["r"].get<int>()};
                const Hex cell = td.root + hexRotate(rel, td.slot);
                if(!occ.count(cell)){
                    m.nodes[idx].cell = cell;
                    occ.insert(cell);
                    placed = true;
                }
            }
            if(!placed) autoPlace.push_back({idx, e});
            else m.nodes[idx].parent = e.value("parent", std::string("root"));
        }
    }
    // 位置の決まっていない物：扇形のマスの、あいている所へ
    for(const Pending& p : autoPlace){
        TreeNode& n = m.nodes[p.node];
        const TreeDir& td = m.dirs[n.dir];
        auto& occ = occupied[td.page];
        for(const Hex& rel : coneCells()){
            const Hex cell = td.root + hexRotate(rel, td.slot);
            if(occ.count(cell)) continue;
            n.cell = cell;
            occ.insert(cell);
            break;
        }
        n.parent = p.e.value("parent", std::string());   // 空 = 下で隣から決める
    }

    // --- 親を決める ---
    //   保存の "root" → そのディレクトリ。保存の id → そのノード（無ければ決め直す）
    //   決まっていなければ、隣のマスのうち、同じ木で根っこに近いノード（無ければ根っこ）
    auto rootDist = [&](const TreeNode& n){ return hexDist(n.cell - m.dirs[n.dir].root); };
    for(int i = 0; i < static_cast<int>(m.nodes.size()); i++){
        TreeNode& n = m.nodes[i];
        if(n.type == NodeType::Root) continue;
        const std::string root = rootId(m.dirs[n.dir].key);
        if(n.parent == "root"){ n.parent = root; continue; }
        if(!n.parent.empty() && m.find(n.parent) >= 0 && m.find(n.parent) != i) continue;
        n.parent.clear();
    }
    for(int i = 0; i < static_cast<int>(m.nodes.size()); i++){
        TreeNode& n = m.nodes[i];
        if(n.type == NodeType::Root || !n.parent.empty()) continue;
        const int myD = rootDist(n);
        int best = -1, bestD = myD;
        for(int k = 0; k < 6; k++){
            const int j = m.nodeAt(m.dirs[n.dir].page, n.cell + hexDir(k));
            if(j < 0 || j == i || m.nodes[j].dir != n.dir) continue;
            const int dd = (m.nodes[j].type == NodeType::Root) ? 0 : rootDist(m.nodes[j]);
            if(dd < bestD){ bestD = dd; best = j; }
        }
        n.parent = (best >= 0) ? m.nodes[best].id : rootId(m.dirs[n.dir].key);
    }
    // 輪になっている・根っこに着かないものは、根っこへつなぎ直す
    for(int i = 0; i < static_cast<int>(m.nodes.size()); i++){
        if(m.nodes[i].type == NodeType::Root) continue;
        int cur = m.find(m.nodes[i].parent), guard = 0;
        while(cur >= 0 && m.nodes[cur].type != NodeType::Root && cur != i && guard++ < 4096) cur = m.find(m.nodes[cur].parent);
        if(cur < 0 || cur == i || guard >= 4096) m.nodes[i].parent = rootId(m.dirs[m.nodes[i].dir].key);
    }
    m.relink();
    return m;
}

inline nlohmann::json loadTreeJson(){
    nlohmann::json j = nlohmann::json::object();
    try{
        std::ifstream f(TREE_PATH);
        if(f.is_open()) f >> j;
    }
    catch(const std::exception&){
        j = nlohmann::json::object();
    }
    return j.is_object() ? j : nlohmann::json::object();
}

// 今の置き方を書き出す（方向 0 に置いたときの、根っこからの位置で）
inline void saveTree(const TreeModel& m){
    nlohmann::json dirs = nlohmann::json::object();
    for(const TreeDir& td : m.dirs) dirs[td.key] = nlohmann::json::array();
    for(const TreeNode& n : m.nodes){
        if(n.type == NodeType::Root || n.dir < 0) continue;
        const TreeDir& td = m.dirs[n.dir];
        const Hex rel = hexRotate(n.cell - td.root, 6 - td.slot);
        const int p = m.find(n.parent);
        const std::string parent = (p >= 0 && m.nodes[p].type == NodeType::Root) ? std::string("root") : n.parent;
        dirs[td.key].push_back({{"id", n.id}, {"q", rel.q}, {"r", rel.r}, {"parent", parent}});
    }
    nlohmann::json j = {{"version", 1}, {"dirs", dirs}};
    std::ofstream f(TREE_PATH);
    if(f.is_open()) f << j.dump(2);
}

} // namespace shoptree