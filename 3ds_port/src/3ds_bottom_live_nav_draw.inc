/* Passive PokéNav view: use the same v4.2 native plates/fonts/cache as the
 * other dock screens. No GBA task, graphics or textures are initialized. */

enum {
    HIT_LNAV_MAP = 0xA8, HIT_LNAV_CONDITION, HIT_LNAV_CONTACTS, HIT_LNAV_RIBBONS,
    HIT_LNAV_ACTIONS, HIT_LNAV_BACK, HIT_LNAV_FILTER, HIT_LNAV_UP, HIT_LNAV_DOWN
};
#define LNAV_LIST_W 166
#define LNAV_LIST_Y (AREA_Y + 26)
#define LNAV_ROW_H 20
#define LNAV_LIST_H (LIVE_NAV_ROWS * LNAV_ROW_H)
#define LNAV_DETAILS_X (AREA_X + LNAV_LIST_W + 4)
#define LNAV_DETAILS_W (AREA_W - LNAV_LIST_W - 4)
#define LNAV_FOOT_Y (LNAV_LIST_Y + LNAV_LIST_H + 3)

static const char *LiveNavMetric(unsigned stat)
{
    static const char *const labels[] = {
        CTR_TEXT("COOL", "CARISMA", "SANG-FROID", "CLASSE", "ESTILO", "COOL", "かっこよさ"),
        CTR_TEXT("BEAUTY", "BELLEZA", "BEAUTÉ", "BELLEZZA", "BELEZA", "SCHÖNHEIT", "うつくしさ"),
        CTR_TEXT("CUTE", "DULZURA", "GRÂCE", "GRAZIA", "FOFURA", "ANMUT", "かわいさ"),
        CTR_TEXT("SMART", "INGENIO", "INTELL.", "ACUME", "INTEL.", "KLUGHEIT", "かしこさ"),
        CTR_TEXT("TOUGH", "DUREZA", "ROBUST.", "GRINTA", "DUREZA", "STÄRKE", "たくましさ")
    };
    return labels[stat < ARRAY_COUNT(labels) ? stat : 0];
}

static void LiveNavButton(const ViewState *s, int x, int y, int w, int h, u8 hit, const u8 *label, bool8 enabled)
{
    bool8 pressed = enabled && s->pressed == hit;
    int oy = Plate(x, y, w, h, !enabled ? sCancelGrey : pressed ? sEmerald : sSlate,
                   pressed ? PLATE_STATE_PRESSED : PLATE_STATE_NORMAL);
    TextIn(label, x, oy, w, h, &sNormal, 'c', STYLE_WHITE, 3);
    if (enabled) AddHit(x, y, w, h, hit);
}

static void DrawLiveNavHome(const ViewState *s)
{
    int w = (AREA_W - 4) / 2;
    LiveNavButton(s, AREA_X, AREA_Y, w, 45, HIT_LNAV_MAP,
        Ascii(CTR_TEXT("HOENN MAP", "MAPA HOENN", "CARTE HOENN", "MAPPA HOENN", "MAPA HOENN", "HOENN-KARTE", "ホウエン マップ")), TRUE);
    LiveNavButton(s, AREA_X + w + 4, AREA_Y, w, 45, HIT_LNAV_CONDITION,
        Ascii(CTR_TEXT("CONDITION", "CONDICIÓN", "CONDITION", "CONDIZIONE", "CONDIÇÃO", "KONDITION", "コンディション")), TRUE);
    LiveNavButton(s, AREA_X, AREA_Y + 49, w, 45, HIT_LNAV_CONTACTS,
        Ascii(CTR_TEXT("MATCH CALL", "MATCH CALL", "MATCH CALL", "MATCH CALL", "MATCH CALL", "MATCH CALL", "エントリーコール")), s->liveNav.match);
    LiveNavButton(s, AREA_X + w + 4, AREA_Y + 49, w, 45, HIT_LNAV_RIBBONS,
        Ascii(CTR_TEXT("RIBBONS", "CINTAS", "RUBANS", "FIOCCHI", "FITAS", "BÄNDER", "リボン")), s->liveNav.ribbons);
    LiveNavButton(s, AREA_X, AREA_Y + 98, AREA_W, 30, HIT_LNAV_ACTIONS,
        Ascii(s->liveNav.pending ? CTR_TEXT("WAITING FOR FIELD", "ESPERANDO", "EN ATTENTE", "ATTESA", "AGUARDANDO", "WARTEN", "まっています")
                                : CTR_TEXT("ACTIONS / ORIGINAL POKéNAV", "ACCIONES / POKéNAV", "ACTIONS / POKéNAV", "AZIONI / POKéNAV", "AÇÕES / POKéNAV", "AKTIONEN / POKéNAV", "ポケナビを ひらく")),
        !s->liveNav.pending);
    int oy = Plate(AREA_X, AREA_Y + 132, AREA_W, 30, sCreamPlate, PLATE_STATE_NORMAL);
    TextIn(Ascii(CTR_TEXT("BROWSE WHILE WALKING", "EXPLORA MIENTRAS CAMINAS", "CONSULTER EN MARCHANT", "CONSULTA CAMMINANDO", "CONSULTE AO ANDAR", "BEIM LAUFEN ANSEHEN", "あるきながら みる")),
           AREA_X, oy, AREA_W, 30, &sSmall, 'c', STYLE_INK, 3);
}

static void DrawLiveNavDetails(const ViewState *s)
{
    int x = LNAV_DETAILS_X, w = LNAV_DETAILS_W;
    Plate(x, LNAV_LIST_Y, w, LNAV_LIST_H, sCreamPlate, PLATE_STATE_NORMAL);
    if (!s->liveNav.total) return;
    TextIn(s->liveNav.name, x + 3, LNAV_LIST_Y + 2, w - 6, 16, &sNormal, 'c', STYLE_INK, 2);
    TextIn(s->liveNav.location, x + 3, LNAV_LIST_Y + 19, w - 6, 13, &sSmall, 'c', STYLE_INK, 2);
    if (s->liveNav.page == LIVE_NAV_CONTACTS)
    {
        if (s->liveNav.contactReady)
            TextIn(Ascii(CTR_TEXT("REMATCH READY", "REVANCHA LISTA", "REVANCHE PRÊTE", "RIVINCITA PRONTA", "REVANCHE PRONTA", "REVANCHE BEREIT", "さいせん できます")),
                   x + 3, LNAV_LIST_Y + 42, w - 6, 24, &sSmall, 'c', STYLE_INK, 2);
        TextIn(Ascii(CTR_TEXT("ACTIONS TO CALL", "ACCIONES PARA LLAMAR", "ACTIONS POUR APPELER", "AZIONI PER CHIAMARE", "AÇÕES PARA LIGAR", "AKTIONEN ZUM ANRUF", "でんわは こうどう")),
               x + 3, LNAV_LIST_Y + 70, w - 6, 24, &sSmall, 'c', STYLE_INK, 2);
        return;
    }
    for (unsigned i = 0; i < 5; ++i)
    {
        int y = LNAV_LIST_Y + 32 + 11 * i;
        unsigned value = s->liveNav.page == LIVE_NAV_RIBBONS ? s->liveNav.ranks[i] : s->liveNav.stats[i];
        TextIn(Ascii(LiveNavMetric(i)), x + 6, y, 69, 12, &sSmall, 'l', STYLE_INK, 0);
        TextIn(Number(value, 3, STR_CONV_MODE_LEFT_ALIGN), x + 80, y, w - 86, 12, &sSmall, 'r', STYLE_INK, 0);
    }
    if (s->liveNav.page == LIVE_NAV_RIBBONS)
    {
        TextIn(Ascii(CTR_TEXT("TOTAL", "TOTAL", "TOTAL", "TOTALE", "TOTAL", "GESAMT", "ごうけい")), x + 6, LNAV_LIST_Y + 86, 70, 12, &sSmall, 'l', STYLE_INK, 0);
        TextIn(Number(s->liveNav.ribbonCount, 3, STR_CONV_MODE_LEFT_ALIGN), x + 80, LNAV_LIST_Y + 86, w - 86, 12, &sSmall, 'r', STYLE_INK, 0);
    }
}

static void DrawLiveNav(const ViewState *s)
{
    if (s->liveNav.page == LIVE_NAV_HOME)
    {
        DrawLiveNavHome(s);
        return;
    }
    LiveNavButton(s, AREA_X, AREA_Y, 63, 23, HIT_LNAV_BACK,
        Ascii(CTR_TEXT("BACK", "ATRÁS", "RETOUR", "INDIETRO", "VOLTAR", "ZURÜCK", "もどる")), TRUE);
    if (s->liveNav.page == LIVE_NAV_CONDITION)
    {
        LiveNavButton(s, AREA_X + 67, AREA_Y, 151, 23, HIT_LNAV_FILTER,
            Ascii(s->liveNav.filter == LIVE_NAV_PARTY
                ? CTR_TEXT("PARTY / SEARCH", "EQUIPO / BUSCAR", "ÉQUIPE / CHERCHE", "SQUADRA / CERCA", "EQUIPE / BUSCA", "TEAM / SUCHE", "てもち / さがす")
                : LiveNavMetric(s->liveNav.filter - 1)), TRUE);
    }
    else
    {
        int x = AREA_X + 67;
        Plate(x, AREA_Y, 151, 23, sCreamPlate, PLATE_STATE_NORMAL);
        TextIn(Ascii(s->liveNav.page == LIVE_NAV_CONTACTS ? CTR_TEXT("MATCH CALL", "MATCH CALL", "MATCH CALL", "MATCH CALL", "MATCH CALL", "MATCH CALL", "エントリーコール")
                                                       : CTR_TEXT("RIBBONS", "CINTAS", "RUBANS", "FIOCCHI", "FITAS", "BÄNDER", "リボン")),
               x, AREA_Y, 151, 23, &sNormal, 'c', STYLE_INK, 2);
    }
    LiveNavButton(s, AREA_X + 222, AREA_Y, AREA_W - 222, 23, HIT_LNAV_ACTIONS,
        Ascii(s->liveNav.pending ? CTR_TEXT("WAIT...", "ESPERA", "ATTENTE", "ATTESA", "AGUARDE", "WARTEN", "まつ")
                                : CTR_TEXT("ACTIONS", "ACCIONES", "ACTIONS", "AZIONI", "AÇÕES", "AKTIONEN", "こうどう")),
        !s->liveNav.pending);
    Plate(AREA_X, LNAV_LIST_Y, LNAV_LIST_W, LNAV_LIST_H, sCreamPlate, PLATE_STATE_NORMAL);
    if (!s->liveNav.rows)
    {
        TextIn(Ascii(s->liveNav.loading ? CTR_TEXT("SCANNING...", "BUSCANDO...", "RECHERCHE...", "RICERCA...", "BUSCANDO...", "SUCHE...", "さがしています")
                                        : CTR_TEXT("NO ENTRIES", "SIN DATOS", "AUCUNE ENTRÉE", "NESSUNA VOCE", "SEM DADOS", "KEINE EINTRÄGE", "データなし")),
               AREA_X, LNAV_LIST_Y, LNAV_LIST_W, LNAV_LIST_H, &sSmall, 'c', STYLE_INK, 3);
    }
    for (unsigned i = 0; i < s->liveNav.rows; ++i)
    {
        int y = LNAV_LIST_Y + i * LNAV_ROW_H;
        bool8 selected = i == s->liveNav.selectedRow;
        int oy = Plate(AREA_X + 1, y, LNAV_LIST_W - 2, LNAV_ROW_H - 1,
                      selected ? sEmerald : sLight, PLATE_STATE_NORMAL);
        TextIn(s->liveNav.row[i].name, AREA_X + 3, oy, 102, LNAV_ROW_H - 1, &sSmall, 'l', selected ? STYLE_WHITE : STYLE_INK, 2);
        if (s->liveNav.page == LIVE_NAV_CONTACTS)
            TextIn(s->liveNav.row[i].desc, AREA_X + 104, oy, 60, LNAV_ROW_H - 1, &sSmall, 'r', selected ? STYLE_WHITE : STYLE_INK, 2);
        else
            TextIn(Number(s->liveNav.row[i].value, 3, STR_CONV_MODE_LEFT_ALIGN),
                   AREA_X + 112, oy, 49, LNAV_ROW_H - 1, &sSmall, 'r', selected ? STYLE_WHITE : STYLE_INK, 2);
        AddHit(AREA_X + 1, y, LNAV_LIST_W - 2, LNAV_ROW_H, HIT_ROW + i);
    }
    DrawLiveNavDetails(s);
    LiveNavButton(s, AREA_X, LNAV_FOOT_Y, 76, 30, HIT_LNAV_UP,
        Ascii(CTR_TEXT("UP", "ARRIBA", "HAUT", "SU", "CIMA", "HOCH", "うえ")), s->liveNav.scroll != 0);
    LiveNavButton(s, AREA_X + 82, LNAV_FOOT_Y, 76, 30, HIT_LNAV_DOWN,
        Ascii(CTR_TEXT("DOWN", "ABAJO", "BAS", "GIÙ", "BAIXO", "RUNTER", "した")), s->liveNav.scroll + s->liveNav.rows < s->liveNav.total);
    Plate(AREA_X + 164, LNAV_FOOT_Y, AREA_W - 164, 30, sCreamPlate, PLATE_STATE_NORMAL);
    TextIn(Number(s->liveNav.total, 3, STR_CONV_MODE_LEFT_ALIGN), AREA_X + 164, LNAV_FOOT_Y,
           AREA_W - 164, 30, &sSmall, 'c', STYLE_INK, 2);
}
