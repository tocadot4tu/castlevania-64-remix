/* Guide (included by minimap.h): the next objective of the main path. Positions come from the game's own
 * data: the exits of every map (table at 0x80186D18: x, y, z, destination, spawn; 0x18 bytes each) and the
 * levers, keys and switches of the map files; what is done comes from the event flags of the save. */
struct GdGoal { int map; float x, y, z; bool at; const char* pt; const char* en; };
static uint32_t GdFlag(uint8_t* r, int id) { return cv64_rd32(r, 0x80389BE4u + (uint32_t)id * 4); }
static int GdItem(uint8_t* r, int id) { return (int8_t)cv64_rd8(r, 0x80389C48u + (uint32_t)id - 1); }
static int GdExits(uint8_t* r, int map, uint32_t* p) {
    if (map < 0 || map > 28) return 0; uint32_t a = cv64_rd32(r, 0x80186D18u + map * 4), b = map == 29 ? 0x80186D18u : cv64_rd32(r, 0x80186D18u + (map + 1) * 4);
    if (a < 0x80186700u || b > 0x80186D18u || b <= a || (b - a) % 0x18) return 0; *p = a; return (int)((b - a) / 0x18);
}
static bool GdExitTo(uint8_t* r, int map, int dest, float px, float py, float pz, GdGoal* g) {
    uint32_t p; int n = GdExits(r, map, &p); float best = 1e30f;
    for (int i = 0; i < n; ++i, p += 0x18) { if ((int16_t)cv64_rd16(r, p + 6) != dest) continue; float x = (int16_t)cv64_rd16(r, p), y = (int16_t)cv64_rd16(r, p + 2), z = (int16_t)cv64_rd16(r, p + 4);
        float d = (x - px) * (x - px) + (y - py) * (y - py) * 4 + (z - pz) * (z - pz); if (d < best) { best = d; g->x = x; g->y = y; g->z = z; g->at = true; } }
    return best < 1e29f;
}
/* first map on the shortest way between two maps of the same area */
static int GdNext(uint8_t* r, int from, int to, uint32_t area) {
    int prev[32], q[32], h = 0, t = 0; for (int& v : prev) v = -1; prev[from] = from; q[t++] = from;
    while (h < t) { int m = q[h++]; uint32_t p; int n = GdExits(r, m, &p); for (int i = 0; i < n; ++i, p += 0x18) { int d = (int16_t)cv64_rd16(r, p + 6); if (d <= 0 || d > 28 || !(area >> d & 1) || prev[d] >= 0) continue; prev[d] = m; q[t++] = d; } }
    if (prev[to] < 0) return -1; while (prev[to] != from) to = prev[to]; return to;
}
#define GD_P(M, X, Y, Z, PT, EN) { GdGoal q = { M, X, Y, Z, true, PT, EN }; return q; }
#define GD_T(PT, EN) { GdGoal q = { map, 0, 0, 0, false, PT, EN }; return q; }
#define GD_X(D, PT, EN) { GdGoal q = { map, 0, 0, 0, false, PT, EN }; GdExitTo(r, map, D, px, py, pz, &q); return q; }
static GdGoal GdPick(uint8_t* r, int map, bool carrie, float px, float py, float pz) {
    switch (map) {
    case 0: { uint32_t f = GdFlag(r, 0);     /* levers in order, and the gate each one opens: 0x800 tiger, 0x200 fence, 0x400 gate of the 4th lever, 0x4000 last gate */
        if (!(f & 0x4000)) {
            if (!(f & 0x804)) GD_P(0, 999, 43, 1819, "Acerte 3 vezes a placa prateada do portão", "Hit the gate's silver plate 3 times")
            if (!(f & 0x900)) GD_P(0, 1750, 4, 1356, "1ª alavanca: abre o portão da gema", "1st lever: opens the gate by the jewel")
            if (!(f & 0x100)) GD_P(0, 1010, 0, 285, "Derrote o homem-tigre para abrir o portão", "Defeat the were-tiger to open the gate")
            if (!(f & 0x200)) { if (pz > 281 && px < 1900) GD_P(0, 952, 0, 281, "Passe pelo portão que abriu", "Go through the gate that opened")
                GD_P(0, 2430, 4, 174, "2ª alavanca: baixa as plataformas", "2nd lever: lowers the platforms") }
            if (!(f & 0x400)) { bool below = py < -40 && px < 1000;     /* the 3rd lever is under the bank, back south of the fence */
                if (pz > -470 && px > 800 && !below) GD_P(0, 1446, 2, -470, "Volte e passe pela grade que abriu", "Go back and through the fence that opened")
                GD_P(0, 697, -242, -76, "3ª alavanca: desça as plataformas, sem cair na água", "3rd lever: climb down, keep out of the water") }
            if (pz > -1182) GD_P(0, 1296, 0, -1182, "Suba e vá ao portão da 4ª alavanca", "Climb back to the 4th lever's gate")
            GD_P(0, 1332, 4, -1366, "4ª alavanca: abre o último portão", "4th lever: opens the last gate") }
        if (px > 300 || pz > -855) GD_P(0, 25, -4, -855, "Último portão aberto: prepare-se para o chefe", "The last gate is open: get ready for the boss")
        GD_X(2, "Vença o chefe e siga para a Muralha do Castelo", "Beat the boss and go on to the Castle Wall") }
    case 1: { bool a = px < 640; uint32_t f = GdFlag(r, 10); bool up = a ? !(f & 0x40) : !(f & 2);     /* the two towers share this map */
        if (a && up) GD_P(1, 199, 444, -2, "Suba a torre", "Climb the tower")
        if (up) GD_P(1, 1088, 444, -315, "Suba a torre esquerda", "Climb the left tower")
        if (a) GD_P(1, 439, 48, -166, "Desça e volte para a muralha", "Go back down to the wall")
        GD_P(1, 843, 48, -166, "Desça e saia pelo portão", "Go down and leave through the gate") }
    case 2: { uint32_t f = GdFlag(r, 10);
        if (!(f & 2)) {
            if (!(f & 0x40)) { if (py > 250 && px < 0) GD_P(2, -296, 306, 69, "Vença a torre: alavanca e chave da Torre Esquerda", "Finish the tower: lever and Left Tower key")
                GD_P(2, -101, 33, 107, "Entre na torre e suba até o topo", "Enter the tower and climb to the top") }
            if (py > 250 && px > 100) GD_P(2, 257, 306, 69, "Puxe a alavanca que abre o portão", "Pull the lever that opens the gate")
            GD_P(2, 121, 33, 107, "Abra a Torre Esquerda com a chave e suba", "Open the Left Tower with the key and climb") }
        GD_X(3, "Portão aberto: vá para a Mansão", "The gate is open: go to the Villa") }
    case 3: case 4: case 5: {
        if (GdFlag(r, 1) & 0x08000000) GD_P(6, -709, 30, 493, "Use a chave do Jardim e entre no Labirinto", "Use the Garden key and enter the Maze")
        if (map == 3) GD_X(4, "Entre na Mansão", "Enter the Villa")
        GD_P(5, -14, 90, -301, "Pegue a chave do Jardim, no Arquivo", "Get the Garden key in the Archives") }
    case 6:
        if (!(GdFlag(r, 11) & 0x20)) GD_T("Ache Malus no labirinto e fuja do jardineiro", "Find Malus in the maze and flee the gardener")
        GD_X(26, "Abra a porta de cobre: vá para a Cripta", "Open the copper door: go to the Crypt")
    case 26: GD_X(0, "Vença o vampiro e saia pela porta do selo", "Beat the vampire and leave by the sealed door")
    case 7: GD_X(25, "Atravesse o Túnel até a saída", "Cross the Tunnel to the exit")
    case 8: { uint32_t f = GdFlag(r, 2); float d1 = (px + 541) * (px + 541) + (pz - 519) * (pz - 519), d2 = (px - 573) * (px - 573) + (pz + 575) * (pz + 575); bool a = !(f & 8), b = !(f & 0x10);
        if (a && (!b || d1 <= d2)) GD_P(8, -541, -59, 519, "Aperte o botão que abre a passagem", "Press the button that opens the way")
        if (b) GD_P(8, 573, -59, -575, "Aperte o botão que abre a passagem", "Press the button that opens the way")
        GD_X(25, "Siga até a saída do Aqueduto", "Follow the Waterway to the exit") }
    case 25: GD_X(9, "Vença a sala e entre no Centro do Castelo", "Clear the room and enter the Castle Center")
    case 9: case 10: case 11: case 12: case 13: case 14: {
        uint32_t f3 = GdFlag(r, 3), f13 = GdFlag(r, 13); int nit = GdItem(r, 21), man = GdItem(r, 22);
        if (GdFlag(r, 8) & 2) GD_P(15, 0, 69, 0, "Pegue o elevador", "Take the elevator")
        if (f13 & 1) GD_P(10, -34, 0, 81, "Ligue o elevador", "Switch the elevator on")
        bool up = (f3 & 0x2000) || (f3 & 0xC000) == 0xC000, low = (f13 & 8) || (f13 & 0x02000100) == 0x02000100;
        if (low) GD_P(9, 557, 25, 25, "Vença o touro e ative o cristal", "Beat the bull and activate the crystal")
        if (up && !(GdFlag(r, 11) & 0x01000000)) GD_P(13, -94, 213, -369, "Resolva o enigma das 3 deusas na Biblioteca", "Solve the three goddesses puzzle in the Library")
        bool n = up ? (f13 & 0x02000000) != 0 : (f3 & 0x4000) != 0, m = up ? (f13 & 0x100) != 0 : (f3 & 0x8000) != 0;
        if (!m && man <= 0) GD_P(9, -14, 0, -659, "Pegue a Mandrágora na sala de tortura", "Get the Mandragora in the torture chamber")
        if (!n && nit <= 0) GD_P(14, -313, 60, 42, "Pegue o Nitro Mágico", "Get the Magical Nitro")
        if (!up) GD_P(12, 4, 60, -185, nit > 0 ? "Leve o Nitro à parede rachada: não pule!" : "Ponha a Mandrágora na parede rachada", nit > 0 ? "Take the Nitro to the cracked wall: don't jump!" : "Set the Mandragora at the cracked wall")
        GD_P(9, 465, 0, 31, nit > 0 ? "Leve o Nitro à parede do subsolo: não pule!" : "Ponha a Mandrágora na parede do subsolo", nit > 0 ? "Take the Nitro to the basement wall: don't jump!" : "Set the Mandragora at the basement wall") }
    case 15: if (carrie) GD_X(18, "Vá para a Torre da Ciência", "Go to the Tower of Science") GD_X(19, "Vá para a Torre do Duelo", "Go to the Duel Tower")
    case 18: GD_X(17, "Ache as chaves e saia para a Torre da Feitiçaria", "Find the keys and leave for the Tower of Sorcery")
    case 17: GD_X(27, "Suba até a Sala dos Relógios", "Climb to the Room of Clocks")
    case 19: GD_X(16, "Vença os duelos e siga para a Torre da Execução", "Win the duels and go on to the Tower of Execution")
    case 16: GD_X(27, "Suba até a Sala dos Relógios", "Climb to the Room of Clocks")
    case 27: GD_X(23, "Vença o guardião e vá para a Torre do Relógio", "Beat the guardian and go to the Clock Tower")
    case 23: GD_X(20, "Ache as 3 chaves e saia da Torre do Relógio", "Find the 3 keys and leave the Clock Tower")
    case 20: GD_X(21, "Suba até a Torre do Castelo", "Climb to Dracula's keep")
    case 21: GD_T("Derrote Drácula", "Defeat Dracula")
    case 24: GD_T("Derrote o verdadeiro Drácula", "Defeat the true Dracula")
    }
    GdGoal q = { -1, 0, 0, 0, false, "", "" }; return q;
}
static GdGoal GdSolve(uint8_t* r, float px, float py, float pz) {
    int map = (int16_t)cv64_rd16(r, 0x80389C90u); GdGoal g = GdPick(r, map, cv64_rd16(r, 0x80389C3Cu) == 1, px, py, pz);
    if (g.map < 0) return g;
    if (g.map != map) {         /* the objective is in another map of the area: point at the door */
        uint32_t area = map >= 9 && map <= 15 ? 0xFE00u : (1u << 3 | 1u << 4 | 1u << 5 | 1u << 6 | 1u << 26); int nx = GdNext(r, map, g.map, area); g.at = false; if (nx >= 0) GdExitTo(r, map, nx, px, py, pz, &g); }
    /* a key lying in sight goes first */
    float best = 700.0f * 700.0f; for (int i = 0; i < 384; ++i) { uint32_t o = 0x80342060u + (uint32_t)i * 0x74u; if ((cv64_rd16(r, o) & 0x7FF) != 0x27) continue; int id = cv64_rd16(r, o + 0x38); if (id < 0x1C || id > 0x28 || cv64_rd32(r, o + 0x40)) continue;
        uint32_t m = cv64_rd32(r, o + 0x24); if (!cv64_addr_ok(m, 0x50)) continue; float x = cv64_rdf(r, m + 0x40), y = cv64_rdf(r, m + 0x44), z = cv64_rdf(r, m + 0x48), d = (x - px) * (x - px) + (z - pz) * (z - pz) + 9 * (y - py) * (y - py);
        if (d < best) { best = d; g.x = x; g.y = y; g.z = z; g.at = true; g.pt = "Pegue a chave"; g.en = "Pick up the key"; } }
    return g;
}
