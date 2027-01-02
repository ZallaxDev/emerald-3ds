/*
 * OPTIONS' help (included by 3ds_bottom_options.inc): what each of the port's
 * options does, shown in a window by the ? before its row. The game's own
 * options (text speed, button mode, sound, battle scene and style) have
 * none, as on the cartridge; only FRAME does, whose windows are few on the
 * 3DS (most menus are this screen's). An extra is named by its settings key, a
 * port option of the game's list by its OPT_* row.
 *
 * The game's font: no ( ) ; " + =, no line breaks (the window wraps at
 * spaces), Japanese in kana with spaces between phrases.
 */

typedef struct
{
    const char *key;   /* the extra's settings key, or NULL for a game row */
    u8 game;           /* the game row (OPT_*) when key is NULL */
    const char *text;
} OptHelp;

static const OptHelp sOptHelp[] = {
    /* GENERAL > MENUS */
    {"classic_menus", 0, CTR_TEXT(
        "The party, bag, trainer card, Pokédex and PC boxes as the original game draws them, in a window on this screen. Off, this screen's own touch menus are used.",
        "El equipo, la mochila, la ficha de entrenador, la Pokédex y las cajas del PC tal como los dibuja el juego original, en una ventana de esta pantalla. Desactivado, se usan los menús táctiles de esta pantalla.",
        "L'équipe, le sac, la carte dresseur, le Pokédex et les boîtes du PC tels que les dessine le jeu original, dans une fenêtre de cet écran. Désactivé, les menus tactiles de cet écran sont utilisés.",
        "Squadra, borsa, scheda allenatore, Pokédex e box del PC come li disegna il gioco originale, in una finestra di questo schermo. Disattivato, si usano i menu tattili di questo schermo.",
        "Equipe, bolsa, cartão de treinador, Pokédex e caixas do PC como o jogo original os desenha, numa janela desta tela. Desligado, são usados os menus de toque desta tela.",
        "Team, Beutel, Trainerpass, Pokédex und PC-Boxen so, wie das Originalspiel sie zeichnet, in einem Fenster dieses Bildschirms. Aus: die eigenen Touch-Menüs dieses Bildschirms.",
        "てもち バッグ トレーナーカード ずかん パソコンの ボックスを もとの ゲームの がめんで この がめんに だします. オフなら タッチ せんようの メニューです.")},
    {"live_party", 0, CTR_TEXT(
        "The POKéMON screen shows your party without pausing the game, so you can keep walking. A Pokémon's actions open the original menu.",
        "La pantalla POKéMON muestra tu equipo sin pausar el juego, así que puedes seguir andando. Las acciones de un Pokémon abren el menú original.",
        "L'écran POKéMON montre votre équipe sans mettre le jeu en pause: vous pouvez continuer à marcher. Les actions d'un Pokémon ouvrent le menu original.",
        "La schermata POKéMON mostra la squadra senza mettere in pausa il gioco: puoi continuare a camminare. Le azioni di un Pokémon aprono il menu originale.",
        "A tela POKéMON mostra a equipe sem pausar o jogo, então você pode continuar andando. As ações de um Pokémon abrem o menu original.",
        "Der POKéMON-Bildschirm zeigt dein Team, ohne das Spiel anzuhalten: Du kannst weiterlaufen. Die Aktionen eines Pokémon öffnen das Originalmenü.",
        "ゲームを とめずに てもちを みられます. あるきながらでも だいじょうぶ. ポケモンの コマンドは もとの メニューで ひらきます.")},
    {"live_bag", 0, CTR_TEXT(
        "The BAG screen shows your items without pausing the game. Using an item opens the original bag.",
        "La pantalla de la MOCHILA muestra tus objetos sin pausar el juego. Usar un objeto abre la mochila original.",
        "L'écran du SAC montre vos objets sans mettre le jeu en pause. Utiliser un objet ouvre le sac original.",
        "La schermata BORSA mostra gli strumenti senza mettere in pausa il gioco. Usare uno strumento apre la borsa originale.",
        "A tela da BOLSA mostra seus itens sem pausar o jogo. Usar um item abre a bolsa original.",
        "Der BEUTEL-Bildschirm zeigt deine Items, ohne das Spiel anzuhalten. Ein Item zu benutzen öffnet den Originalbeutel.",
        "ゲームを とめずに バッグの どうぐを みられます. どうぐを つかうと もとの バッグが ひらきます.")},
    {"bag_sort", 0, CTR_TEXT(
        "Puts a pocket of the Bag in order with START or the button on its screen: by type, then by name. TMs and Berries are always in order.",
        "Ordena un bolsillo de la Bolsa con START o el botón de su pantalla: por tipo y luego por nombre. Las MT y Bayas ya están ordenadas.",
        "Range une poche du Sac avec START ou le bouton de son écran : par type, puis par nom. CT et Baies sont toujours rangées.",
        "Ordina una tasca della Borsa con START o il pulsante sullo schermo: per tipo, poi per nome. MT e Bacche sono già in ordine.",
        "Organiza um bolso da BOLSA com START ou com o botão da tela: por tipo e, na vez seguinte, por nome. MTs e FRUTAS já ficam em ordem.",
        "Sortiert eine Beuteltasche mit START oder dem Knopf auf dem Schirm: nach Art, dann nach Name. TMs und Beeren sind immer sortiert.",
        "スタートか がめんの ボタンで バッグの ポケットを せいとんします. しゅるいじゅん, つぎは なまえじゅんです.")},
    {"more_registered", 0, CTR_TEXT(
        "Registers up to four key items. With more than one, Y (SELECT) opens a menu to choose which to use.",
        "Registra hasta cuatro objetos clave. Con más de uno, Y (SELECT) abre un menú para elegir cuál usar.",
        "Enregistre jusqu'à quatre objets rares. Avec plus d'un, Y (SELECT) ouvre un menu pour choisir.",
        "Registra fino a quattro strumenti base. Con più di uno, Y (SELECT) apre un menu per scegliere quale usare.",
        "Registra até quatro itens-chave. Com mais de um, o Y (SELECT) abre um menu com botões para escolher qual usar.",
        "Registriert bis zu vier Basis-Items. Bei mehr als einem öffnet Y (SELECT) ein Menü zur Auswahl.",
        "たいせつなものを 4つまで とうろくできます. 2つ いじょうなら Yか SELECTで えらべます.")},
    {"rename_mon", 0, CTR_TEXT(
        "Adds RENAME to a Pokémon's menu, with no trip to the Name Rater. Not for traded Pokémon nor in battle facilities.",
        "Añade MOTE al menú de un Pokémon, sin ir al Inspector de Motes. No con Pokémon intercambiados ni en instalaciones de combate.",
        "Ajoute SURNOM au menu d'un Pokémon, sans passer par le Juge des Noms. Pas pour les Pokémon échangés ni dans les zones de combat.",
        "Aggiunge NOME al menu di un Pokémon, senza andare dal Giudice dei Nomi. Non per i Pokémon scambiati né nelle strutture di lotta.",
        "Põe APELIDO no menu de um Pokémon, sem ir até SLATEPORT. Não vale para Pokémon recebidos em troca nem nos desafios de batalha.",
        "Fügt dem Menü eines Pokémon SPITZNAME hinzu, ohne den Namen-Bewerter. Nicht bei getauschten Pokémon oder in Kampfeinrichtungen.",
        "ポケモンの メニューで ニックネームを かえられます. こうかんした ポケモンと バトルしせつでは つかえません.")},

    /* GENERAL > SYSTEM */
    {"speed", 0, CTR_TEXT(
        "How fast the whole game runs: 1x is normal, up to 4x. On a New 3DS, ZL and ZR change it too.",
        "Velocidad de todo el juego: 1x es la normal, hasta 4x. En una New 3DS también se cambia con ZL y ZR.",
        "Vitesse de tout le jeu: 1x est normale, jusqu'à 4x. Sur New 3DS, ZL et ZR la changent aussi.",
        "Velocità di tutto il gioco: 1x è normale, fino a 4x. Su New 3DS si cambia anche con ZL e ZR.",
        "Velocidade de todo o jogo: 1x é a normal, até 4x. No New 3DS, ZL e ZR também a mudam.",
        "Tempo des ganzen Spiels: 1x ist normal, bis 4x. Auf dem New 3DS auch mit ZL und ZR.",
        "ゲーム ぜんたいの はやさです. 1x が ふつうで 4x まで. New 3DS では ZL と ZR でも かえられます.")},
    {"audio_clock", 0, CTR_TEXT(
        "Keeps the game and its music in real time when a frame runs late, with the sound mixed on the console's own clock. Leave it on unless the sound misbehaves.",
        "Mantiene el juego y la música a tiempo real aunque un fotograma se retrase, con el sonido al ritmo del reloj de la consola. Déjalo activado salvo que el sonido falle.",
        "Garde le jeu et la musique en temps réel même si une image prend du retard, le son suivant l'horloge de la console. Laissez-le activé sauf si le son pose problème.",
        "Mantiene gioco e musica in tempo reale anche se un fotogramma è in ritardo, con il suono sull'orologio della console. Lascialo attivo salvo problemi audio.",
        "Mantém o jogo e a música em tempo real mesmo quando um quadro atrasa, com o som no relógio do console. Deixe ligado, a não ser que o som falhe.",
        "Hält Spiel und Musik in Echtzeit, auch wenn ein Bild zu spät kommt, der Ton folgt der Uhr der Konsole. Nur ausschalten, wenn der Ton Probleme macht.",
        "がめんが おくれても ゲームと おんがくを ほんとうの じかんに あわせます. おとが おかしい ときだけ オフに してください.")},
    {CTR_BOOT_SEED_KEY, 0, CTR_TEXT(
        "Starts the game's random numbers from the console's timer when it boots and on a soft reset. Off, Emerald's fixed seed is used, as on the cartridge, for RNG manipulation.",
        "Inicia los números aleatorios del juego con el temporizador de la consola al arrancar y al reiniciar. Desactivada, usa la semilla fija de Esmeralda, como el cartucho, útil para manipular la RNG.",
        "Initialise les nombres aléatoires avec le minuteur de la console au démarrage et au redémarrage. Désactivée, la graine fixe d'Émeraude comme sur la cartouche, utile pour manipuler la RNG.",
        "Inizializza i numeri casuali con il timer della console all'avvio e al riavvio. Disattivata, usa il seme fisso di Smeraldo come la cartuccia, utile per manipolare l'RNG.",
        "Inicia os números aleatórios com o temporizador do console ao ligar e ao reiniciar. Desligada, usa a semente fixa do Esmeralda, como o cartucho, útil para manipular o RNG.",
        "Startet die Zufallszahlen beim Einschalten und Neustart mit dem Timer der Konsole. Aus: der feste Startwert von Smaragd wie auf dem Modul, nützlich für RNG-Manipulation.",
        "きどうと リセットの ときに ランダムの たねを ほんたいの タイマーで きめます. オフなら カートリッジと おなじ こていの たねです.")},
    {NULL, OPT_FRAME, CTR_TEXT(
        "The border of the game's own windows, such as the ones shown when setting the wall clock. Message boxes keep theirs, as in the original game, and this screen's menus have their own look.",
        "El borde de las ventanas propias del juego, como las que salen al poner en hora el reloj de pared. Los cuadros de mensajes conservan el suyo, como en el juego original, y los menús de esta pantalla tienen su propio diseño.",
        "Le bord des fenêtres du jeu, comme celles affichées au réglage de l'horloge murale. Les messages gardent le leur, comme dans le jeu original, et les menus de cet écran ont leur propre style.",
        "Il bordo delle finestre del gioco, come quelle mostrate quando si regola l'orologio a muro. I messaggi mantengono il loro, come nel gioco originale, e i menu di questo schermo hanno uno stile proprio.",
        "A borda das janelas do próprio jogo, como as que aparecem ao acertar o relógio de parede. As caixas de mensagem mantêm a sua, como no jogo original, e os menus desta tela têm visual próprio.",
        "Der Rand der eigenen Fenster des Spiels, zum Beispiel beim Stellen der Wanduhr. Nachrichten behalten ihren, wie im Original, und die Menüs dieses Bildschirms haben ihr eigenes Aussehen.",
        "ゲームの ウインドウの わくです. かべの とけいを あわせる ときなどに でます. メッセージの わくと この がめんの メニューは かわりません.")},
    {NULL, OPT_FPS, CTR_TEXT(
        "Shows the frames per second in a corner of the screen, to see how smoothly the game runs.",
        "Muestra los fotogramas por segundo en una esquina de la pantalla, para ver lo fluido que va el juego.",
        "Affiche les images par seconde dans un coin de l'écran, pour voir la fluidité du jeu.",
        "Mostra i fotogrammi al secondo in un angolo dello schermo, per vedere quanto è fluido il gioco.",
        "Mostra os quadros por segundo num canto da tela, para ver a fluidez do jogo.",
        "Zeigt die Bilder pro Sekunde in einer Ecke, um zu sehen, wie flüssig das Spiel läuft.",
        "1びょうの コマすうを がめんの すみに だします.")},

    {"field_zoom", 0, CTR_TEXT(
        "x2 shows the 2D world at twice its size, pixel by pixel. Texts, menus and the 3D world stay as they are. Some puzzles always use it.",
        "x2 muestra el mundo 2D al doble de tamaño, píxel a píxel. Los textos, los menús y el mundo 3D no cambian. Algunos puzles lo usan siempre.",
        "x2 montre le monde 2D deux fois plus grand, pixel par pixel. Textes, menus et monde 3D ne changent pas. Certaines énigmes l'utilisent toujours.",
        "x2 mostra il mondo 2D a grandezza doppia, pixel per pixel. Testi, menu e mondo 3D restano uguali. Alcuni enigmi lo usano sempre.",
        "x2 mostra o mundo 2D com o dobro do tamanho, pixel a pixel. Textos, menus e o mundo 3D não mudam. Alguns quebra-cabeças sempre o usam.",
        "x2 zeigt die 2D-Welt doppelt so groß, Pixel für Pixel. Texte, Menüs und die 3D-Welt bleiben gleich. Manche Rätsel nutzen es immer.",
        "x2 は 2D の せかいを ちょうど 2ばいの おおきさで みせます. もじや メニューや 3D の せかいは かわりません. なぞときの ばしょでは いつも x2 です.")},
    {"text_box", 0, CTR_TEXT(
        "The box of conversations, signs and PokéNav calls. LIGHT and DARK: larger, with a new letter. GBA: the same box with the game's letter. CLASSIC: as on the GBA. Battle messages take the letter too.",
        "El cuadro de conversaciones, carteles y llamadas del PokéNav. CLARO y OSCURO: más grande y con letra nueva. GBA: el mismo cuadro con la letra del juego. CLÁSICO: como en la GBA. La letra vale también en los combates.",
        "La boîte des dialogues, des panneaux et des appels du PokéNav. CLAIR et SOMBRE : plus grande, avec une nouvelle police. GBA : la même avec la police du jeu. CLASSIQUE : comme sur GBA. La police sert aussi en combat.",
        "Il riquadro di dialoghi, cartelli e chiamate del PokéNav. CHIARO e SCURO: più grande, con un nuovo carattere. GBA: lo stesso con il carattere del gioco. CLASSICO: come su GBA. Il carattere vale anche nelle lotte.",
        "A caixa das conversas, placas e chamadas do PokéNav. CLARO e ESCURO: maior, com letra nova. GBA: a mesma caixa com a letra do jogo. CLÁSSICO: como no GBA. A letra vale também nas batalhas.",
        "Das Feld für Gespräche, Schilder und PokéNav-Anrufe. HELL und DUNKEL: größer, mit neuer Schrift. GBA: dasselbe mit der Schrift des Spiels. KLASSISCH: wie auf dem GBA. Die Schrift gilt auch im Kampf.",
        "かいわや かんばん ポケナビの メッセージ ウインドウです. あかるい と くらい は おおきくて あたらしい もじです. GBA は ゲームの もじ クラシックは もとの ままです. もじは バトルでも かわります.")},

    /* 3D > CAMERA */
    {NULL, OPT_VOXEL, CTR_TEXT(
        "Draws the overworld as a 3D voxel world instead of the original flat maps. The other options of this tab need it on.",
        "Dibuja el mundo como un mundo 3D de vóxeles en lugar de los mapas planos originales. Las demás opciones de esta pestaña lo necesitan activado.",
        "Affiche le monde en 3D, en voxels, au lieu des cartes plates originales. Les autres options de cet onglet en ont besoin.",
        "Disegna il mondo in 3D a voxel invece delle mappe piatte originali. Le altre opzioni di questa scheda richiedono che sia attivo.",
        "Desenha o mundo em 3D, com voxels, em vez dos mapas planos originais. As outras opções desta aba precisam dele ligado.",
        "Zeigt die Oberwelt als 3D-Voxelwelt statt der flachen Originalkarten. Die anderen Optionen dieses Reiters brauchen es.",
        "フィールドを もとの ひらたい マップの かわりに 3D の ボクセルで えがきます. この タブの ほかの せっていは これが ひつようです.")},
    {NULL, OPT_VOXEL_PITCH, CTR_TEXT(
        "The tilt of the 3D camera over the player. Change it to see more of the horizon or more from above.",
        "La inclinación de la cámara 3D sobre el jugador. Cámbiala para ver más horizonte o más desde arriba.",
        "L'inclinaison de la caméra 3D au-dessus du joueur. Changez-la pour voir plus d'horizon ou plus de dessus.",
        "L'inclinazione della telecamera 3D sopra il giocatore. Cambiala per vedere più orizzonte o più dall'alto.",
        "A inclinação da câmera 3D sobre o jogador. Mude para ver mais horizonte ou mais de cima.",
        "Die Neigung der 3D-Kamera über dem Spieler. Ändern, um mehr Horizont oder mehr von oben zu sehen.",
        "3D カメラの かたむきです. とおくまで みるか うえから みるかを かえられます.")},
    {NULL, OPT_VOXEL_ZOOM, CTR_TEXT(
        "How close the 3D camera is: a higher percentage brings it nearer to the player.",
        "La distancia de la cámara 3D: un porcentaje mayor la acerca al jugador.",
        "La distance de la caméra 3D: un pourcentage plus grand la rapproche du joueur.",
        "La distanza della telecamera 3D: una percentuale più alta la avvicina al giocatore.",
        "A distância da câmera 3D: uma porcentagem maior a aproxima do jogador.",
        "Der Abstand der 3D-Kamera: Ein höherer Prozentwert bringt sie näher an den Spieler.",
        "3D カメラの ちかさです. パーセントが おおきいほど ちかく なります.")},
    {NULL, OPT_VOXEL_BLUR, CTR_TEXT(
        "Blurs the far part of the 3D view, like a miniature photo. The percentage is its strength.",
        "Desenfoca la parte lejana de la vista 3D, como una foto de maqueta. El porcentaje es su intensidad.",
        "Floute la partie lointaine de la vue 3D, comme une photo de maquette. Le pourcentage est sa force.",
        "Sfoca la parte lontana della vista 3D, come la foto di un plastico. La percentuale è l'intensità.",
        "Desfoca a parte distante da vista 3D, como foto de maquete. A porcentagem é a intensidade.",
        "Macht den fernen Teil des 3D-Bilds unscharf, wie ein Miniaturfoto. Der Prozentwert ist die Stärke.",
        "3D の がめんの とおくを ぼかして ミニチュアの しゃしんの ように します. パーセントは つよさです.")},

    /* 3D > PICTURE */
    {"voxel_stereo", 0, CTR_TEXT(
        "The 3D slider's depth in the 3D world. AUTO: only on a New 3DS, since an older 3DS would lose speed.",
        "El efecto del regulador 3D en el mundo 3D. AUTO: solo en una New 3DS, porque una 3DS antigua iría más lenta.",
        "L'effet du curseur 3D dans le monde 3D. AUTO: seulement sur New 3DS, une ancienne 3DS ralentirait.",
        "L'effetto del cursore 3D nel mondo 3D. AUTO: solo su New 3DS, perché una 3DS vecchia rallenterebbe.",
        "O efeito do controle 3D no mundo 3D. AUTO: só no New 3DS, pois um 3DS antigo ficaria lento.",
        "Die Wirkung des 3D-Reglers in der 3D-Welt. AUTO: nur auf dem New 3DS, ein alter 3DS würde langsamer.",
        "3D ボリュームで 3D の せかいを りったいに みせます. オートは New 3DS だけ オンです.")},
    {"voxel_depth", 0, CTR_TEXT(
        "How deep the 3D effect goes with the 3D slider all the way up.",
        "Cuánta profundidad da el efecto 3D con el regulador 3D al máximo.",
        "La profondeur de l'effet 3D avec le curseur 3D au maximum.",
        "Quanta profondità dà l'effetto 3D con il cursore 3D al massimo.",
        "Quanta profundidade o efeito 3D dá com o controle 3D no máximo.",
        "Wie tief der 3D-Effekt bei ganz aufgedrehtem 3D-Regler wirkt.",
        "3D ボリュームを いっぱいに した ときの おくゆきの ふかさです.")},
    {"voxel_shadows", 0, CTR_TEXT(
        "LOW: simple shadows. HIGH: shadows with the exact shape of what casts them, sharper but slower. A New 3DS starts on HIGH.",
        "BAJA: sombras sencillas. ALTA: sombras con la forma exacta de lo que las proyecta, más nítidas pero más lentas. En una New 3DS empieza en ALTA.",
        "BASSE: ombres simples. HAUTE: ombres à la forme exacte de ce qui les projette, plus nettes mais plus lentes. HAUTE par défaut sur New 3DS.",
        "BASSA: ombre semplici. ALTA: ombre con la forma esatta di ciò che le proietta, più nitide ma più lente. ALTA di base su New 3DS.",
        "BAIXA: sombras simples. ALTA: sombras com a forma exata do que as projeta, mais nítidas porém mais lentas. ALTA por padrão no New 3DS.",
        "NIEDRIG: einfache Schatten. HOCH: Schatten in der genauen Form ihres Werfers, schärfer, aber langsamer. Auf dem New 3DS standardmäßig HOCH.",
        "ひくい は かんたんな かげ. たかい は ものの かたちどおりの かげで きれいですが おもく なります.")},
    {"voxel_sprite_filter", 0, CTR_TEXT(
        "PIXEL: original crisp art. SMOOTH: softer pixels. SHARP: narrower blending on small sprites, smooth on larger ones.",
        "PÍXEL: original. SUAVE: mezcla los píxeles. NÍTIDO: mezcla más estrecha en sprites pequeños; suave en los grandes.",
        "PIXEL : original. LISSE : pixels adoucis. NET : mélange plus étroit sur les petits sprites, lisse sur les grands.",
        "PIXEL: originale. MORBIDO: pixel levigati. NITIDO: fusione più stretta per sprite piccoli, morbida per i grandi.",
        "PIXEL: original. SUAVE: mistura pixels. NÍTIDO: mistura mais estreita em sprites pequenos, suave nos grandes.",
        "PIXEL: Original. WEICH: glatte Pixel. SCHARF: schmalere Übergänge bei kleinen Sprites, weich bei großen.",
        "ピクセルは もとの え. なめらかは ぼかし. くっきりは ちいさい スプライトの ぼかしを へらします.")},

    /* 3D > EFFECTS */
    {NULL, OPT_VOXEL_BATTLE, CTR_TEXT(
        "Battles take place over the 3D world around you instead of the original backgrounds.",
        "Los combates se ven sobre el mundo 3D que te rodea en lugar de los fondos originales.",
        "Les combats se déroulent sur le monde 3D qui vous entoure au lieu des décors originaux.",
        "Le lotte si svolgono sul mondo 3D intorno a te invece degli sfondi originali.",
        "As batalhas acontecem sobre o mundo 3D ao seu redor em vez dos fundos originais.",
        "Kämpfe spielen in der 3D-Welt um dich herum, nicht vor den Originalhintergründen.",
        "バトルを もとの はいけいの かわりに まわりの 3D の せかいで おこないます.")},
#ifdef CTR_BATTLE_TAUNT
    {"battle_taunt", 0, CTR_TEXT(
        "Idle animations about every 3 seconds at the action menu, sometimes a taunt with a cry. With BOTH, the side that is ahead taunts first more often and the other answers.",
        "Animaciones cada 3 segundos en el menú de combate, a veces una provocación con grito. Con AMBOS, quien va ganando provoca más y el otro responde.",
        "Animations toutes les 3 secondes au menu de combat, parfois une provocation avec cri. Avec LES DEUX, celui qui mène provoque plus souvent et l'autre répond.",
        "Animazioni ogni 3 secondi nel menu di lotta, a volte una provocazione con verso. Con ENTRAMBI, chi è in vantaggio provoca più spesso e l'altro risponde.",
        "Animações a cada 3 segundos no menu de batalha, às vezes uma provocação com grito. Com AMBOS, quem está na frente provoca mais e o outro responde.",
        "Etwa alle 3 Sekunden Animationen im Kampfmenü, manchmal eine Provokation mit Ruf. Bei BEIDE provoziert die führende Seite öfter und die andere antwortet.",
        "バトルで 3びょうごとに うごきます。ときどき なきごえで ちょうはつ。りょうほう なら ゆうりな ほうが さきに ちょうはつします。")},
    {"battle_slow_faint", 0, CTR_TEXT(
        "A fainting Pokémon's picture slows down during its last cry before it falls, as in later games. No extra movement.",
        "El dibujo del Pokémon debilitado se ralentiza durante su último grito antes de caer. Sin movimiento extra.",
        "L'image du Pokémon K.O. ralentit pendant son dernier cri avant de tomber. Aucun mouvement en plus.",
        "L'immagine del Pokémon esausto rallenta durante l'ultimo verso prima di cadere. Nessun movimento in più.",
        "A imagem do Pokémon desmaiado desacelera durante o último grito antes de cair. Sem movimento extra.",
        "Das Bild des besiegten Pokémon wird beim letzten Ruf langsamer, bevor es fällt. Keine zusätzliche Bewegung.",
        "ひんしの ポケモンの えが さいごの なきごえで ゆっくり うごきます。")},
#endif
    {"battle_speed_fx", 0, CTR_TEXT(
        "The zoom blur and speed lines when a 3D battle starts. The rest of the entrance stays either way.",
        "El desenfoque de zoom y las líneas de velocidad al empezar un combate 3D. El resto de la entrada se mantiene igual.",
        "Le flou de zoom et les lignes de vitesse au début d'un combat 3D. Le reste de l'entrée ne change pas.",
        "La sfocatura zoom e le linee di velocità all'inizio di una lotta 3D. Il resto dell'entrata resta uguale.",
        "O desfoque de zoom e as linhas de velocidade ao começar uma batalha 3D. O resto da entrada continua igual.",
        "Zoom-Unschärfe und Tempolinien beim Start eines 3D-Kampfs. Der Rest des Auftakts bleibt gleich.",
        "3D バトルの はじまりの ズームの ぼかしと スピードせんです.")},
    {"fly_enhanced", 0, CTR_TEXT(
        "Fly in the 3D world. CLOUDS: the camera climbs into the clouds and comes down over the new place. FULL: you also see the flight across the sky, with flying Pokémon.",
        "VUELO en el mundo 3D. NUBES: la cámara sube a las nubes y baja sobre el nuevo lugar. COMPLETO: además ves el viaje por el cielo, con Pokémon voladores.",
        "VOL dans le monde 3D. NUAGES: la caméra monte dans les nuages et redescend sur le nouveau lieu. COMPLET: on voit aussi le voyage dans le ciel, avec des Pokémon volants.",
        "VOLO nel mondo 3D. NUVOLE: la telecamera sale tra le nuvole e scende sul nuovo luogo. COMPLETO: vedi anche il viaggio nel cielo, con Pokémon volanti.",
        "VOO no mundo 3D. NUVENS: a câmera sobe às nuvens e desce sobre o novo lugar. COMPLETO: você também vê a viagem pelo céu, com Pokémon voadores.",
        "FLIEGEN in der 3D-Welt. WOLKEN: Die Kamera steigt in die Wolken und sinkt über dem neuen Ort. VOLL: Du siehst auch den Flug über den Himmel, mit fliegenden Pokémon.",
        "3D の せかいの そらをとぶ です. くも は くもの なかを とおります. フル は そらの たびと とぶ ポケモンも みえます.")},

    /* WORLD > FIELD */
    {"visible_wild", 0, CTR_TEXT(
        "Wild Pokémon appear where you can see them in grass and water, and touching one starts the battle. MANY: they are the only encounters when walking or surfing.",
        "Los Pokémon salvajes aparecen a la vista en la hierba y el agua, y al tocarlos empieza el combate. MUCHOS: son los únicos encuentros al andar o surfear.",
        "Les Pokémon sauvages apparaissent visibles dans l'herbe et l'eau, et le combat commence en les touchant. BEAUCOUP: ce sont les seules rencontres en marchant ou en surfant.",
        "I Pokémon selvatici appaiono visibili nell'erba e nell'acqua e la lotta inizia toccandoli. MOLTE: sono gli unici incontri camminando o surfando.",
        "Pokémon selvagens aparecem visíveis na grama e na água, e a batalha começa ao tocá-los. MUITOS: são os únicos encontros ao andar ou surfar.",
        "Wilde Pokémon erscheinen sichtbar in Gras und Wasser, ein Kampf beginnt bei Berührung. VIELE: Sie sind die einzigen Begegnungen beim Laufen oder Surfen.",
        "やせいの ポケモンが くさむらや みずに みえて ふれると バトルに なります. たくさん なら それだけが でます.")},
    {"wild_chase", 0, CTR_TEXT(
        "Visible wild Pokémon that notice you hop and run after you. SOME: one in three. ALL: every one.",
        "Los Pokémon salvajes visibles que te ven dan un salto y te persiguen. ALGUNOS: uno de cada tres. TODOS: todos.",
        "Les Pokémon sauvages visibles qui vous remarquent sautent et vous poursuivent. CERTAINS: un sur trois. TOUS: tous.",
        "I Pokémon selvatici visibili che ti notano saltano e ti inseguono. ALCUNI: uno su tre. TUTTI: tutti.",
        "Pokémon selvagens visíveis que notam você pulam e o perseguem. ALGUNS: um em cada três. TODOS: todos.",
        "Sichtbare wilde Pokémon, die dich bemerken, hüpfen und verfolgen dich. EINIGE: jedes dritte. ALLE: alle.",
        "みえる やせいの ポケモンが きづくと おいかけて きます. ときどき は 3びきに 1ぴき です.")},
    {"follower", 0, CTR_TEXT(
        "The first Pokémon of your party walks behind you.",
        "El primer Pokémon de tu equipo camina detrás de ti.",
        "Le premier Pokémon de votre équipe vous suit.",
        "Il primo Pokémon della squadra cammina dietro di te.",
        "O primeiro Pokémon da equipe anda atrás de você.",
        "Das erste Pokémon deines Teams läuft hinter dir her.",
        "てもちの せんとうの ポケモンが うしろを ついて あるきます.")},
    {"run_indoors", 0, CTR_TEXT(
        "Lets you run with the Running Shoes inside buildings and other places where the game normally does not.",
        "Permite correr con las Deportivas dentro de edificios y en otros lugares donde el juego normalmente no deja.",
        "Permet de courir avec les Chaussures de Sport dans les bâtiments et les autres lieux où le jeu l'interdit.",
        "Permette di correre con le Scarpe da Corsa negli edifici e negli altri luoghi in cui il gioco non lo consente.",
        "Permite correr com os Tênis de Correr dentro de prédios e em outros lugares onde o jogo não deixa.",
        "Erlaubt Rennen mit den Turbotretern in Gebäuden und an anderen Orten, wo das Spiel es sonst verbietet.",
        "ランニングシューズで たてものの なかなど ふだん はしれない ところでも はしれます.")},
    {"field_hms", 0, CTR_TEXT(
        "A Pokémon that can learn an HM uses it in the field without knowing the move. You still need the HM and its badge.",
        "Un Pokémon que pueda aprender una MO la usa fuera de combate sin conocer el movimiento. Sigues necesitando la MO y su medalla.",
        "Un Pokémon qui peut apprendre une CS l'utilise hors combat sans connaître la capacité. Il faut toujours la CS et son badge.",
        "Un Pokémon che può imparare una MN la usa fuori dalla lotta senza conoscere la mossa. Servono comunque la MN e la sua medaglia.",
        "Um Pokémon que possa aprender uma MO a usa fora de batalha sem saber o golpe. Ainda é preciso ter a MO e a insígnia.",
        "Ein Pokémon, das eine VM erlernen kann, setzt sie im Feld ein, ohne die Attacke zu kennen. VM und Orden sind weiter nötig.",
        "ひでんわざを おぼえられる ポケモンが わざを しらなくても フィールドで つかえます. ひでんマシンと バッジは ひつようです.")},
    {"npc_names", 0, CTR_TEXT(
        "Shows who is talking on a tag over the message box, instead of at the start of the text. Only characters the game gives a name.",
        "Muestra quién habla en una etiqueta sobre el cuadro de texto, y no al principio del texto. Solo personajes a los que el juego da nombre.",
        "Affiche qui parle sur une étiquette au-dessus du texte, et non au début du texte. Seulement les personnages que le jeu nomme.",
        "Mostra chi parla su un'etichetta sopra il testo, invece che all'inizio del testo. Solo i personaggi a cui il gioco dà un nome.",
        "Mostra quem está falando em uma etiqueta acima da caixa de texto, e não no começo da fala. Só os personagens que têm nome no jogo.",
        "Zeigt auf einem Schild über dem Textfeld, wer spricht, statt am Anfang des Textes. Nur Figuren, die im Spiel einen Namen haben.",
        "はなしている ひとの なまえを メッセージの うえに だします.")},

    /* WORLD > MOVES */
    {"relearn_moves", 0, CTR_TEXT(
        "Adds RELEARN to a Pokémon's menu: the moves it learned by level and has forgotten, with no Heart Scale. Not in battle facilities.",
        "Añade RECORDAR al menú de un Pokémon: los movimientos que aprendió por nivel y olvidó, sin Escama Corazón. No en las instalaciones de combate.",
        "Ajoute RAPPELER au menu d'un Pokémon : les capacités apprises par niveau puis oubliées, sans Écaille Cœur. Pas dans les zones de combat.",
        "Aggiunge RICORDA al menu di un Pokémon: le mosse imparate per livello e dimenticate, senza Squama Cuore. Non nelle strutture di lotta.",
        "Põe RELEMBRAR no menu de um Pokémon: os golpes que ele aprendeu por nível e esqueceu, sem gastar Escama Coração. Não vale nos desafios de batalha.",
        "Fügt dem Menü eines Pokémon ERINNERN hinzu: per Level erlernte, vergessene Attacken, ohne Herzschuppe. Nicht in Kampfeinrichtungen.",
        "ポケモンの メニューに おもいだすが ふえます. レベルで おぼえて わすれた わざを ハートのウロコ なしで おもいだせます. バトルしせつでは つかえません.")},
    {"relearn_more", 0, CTR_TEXT(
        "RELEARN and the Move Relearner also list the moves of the stages a Pokémon evolved from, up to its level, and those of the tutors who have already taught in this game. So a one-time tutor can teach again, and legality checkers may reject some combinations.",
        "RECORDAR y el Recordador de movimientos muestran también los movimientos de sus formas anteriores, hasta su nivel, y los de los tutores que ya enseñaron en esta partida. Así un tutor de un solo uso puede enseñar otra vez, y un verificador de legalidad puede rechazar algunas combinaciones.",
        "RAPPELER et le Maître des Capacités proposent aussi les capacités des stades précédents, jusqu'à son niveau, et celles des maîtres qui ont déjà enseigné dans cette partie. Un maître à usage unique peut donc réenseigner, et un vérificateur de légalité peut refuser certaines combinaisons.",
        "RICORDA e l'Insegnamosse mostrano anche le mosse degli stadi precedenti, fino al suo livello, e quelle dei maestri che hanno già insegnato in questa partita. Così un maestro che insegna una sola volta può farlo ancora, e un verificatore di legalità può rifiutare certe combinazioni.",
        "RELEMBRAR e o Tutor de Golpes de Fallarbor mostram também os golpes das formas anteriores do Pokémon, até o nível dele, e os dos tutores que já ensinaram neste jogo. Assim, um tutor que só ensina uma vez pode ensinar de novo, e verificadores de legalidade podem recusar certas combinações.",
        "ERINNERN und der Attacken-Helfer zeigen auch die Attacken der Vorstufen, bis zu seinem Level, und die der Lehrer, die in diesem Spiel schon eine gelehrt haben. So lehrt auch ein einmaliger Lehrer erneut, und Legalitätsprüfer lehnen manche Kombinationen vielleicht ab.",
        "しんかまえの わざと もう おしえてもらった ひとの わざも おもいだせます. しんかまえの わざは いまの レベルまで です. 1どだけの わざも また おぼえられます. せいきの データと みなされない くみあわせも あります.")},
    {"forget_hms", 0, CTR_TEXT(
        "Lets a new move replace an HM move, with no trip to the Move Deleter. The HM can teach it again.",
        "Permite que un movimiento nuevo reemplace a uno de MO, sin ir al Borramovimientos. La MO puede enseñarlo otra vez.",
        "Une nouvelle capacité peut remplacer celle d'une CS, sans passer par l'Effaceur. La CS peut l'enseigner à nouveau.",
        "Una mossa nuova può sostituire quella di una MN, senza andare dall'Eliminamosse. La MN può insegnarla di nuovo.",
        "Deixa um golpe novo entrar no lugar de um golpe de MO, sem ir ao Apagador de Golpes. A MO pode ensiná-lo de novo.",
        "Eine neue Attacke kann eine VM-Attacke ersetzen, ohne den Attacken-Verlerner. Die VM kann sie erneut beibringen.",
        "あたらしい わざを ひでんわざの かわりに おぼえられます. わざわすれじいさんは いりません. ひでんマシンで また おぼえられます.")},
    {"move_effect", 0, CTR_TEXT(
        "Each move tells how it does against the foe: super effective, effective, not very effective or no effect. With two foes, one label for each. Only for species you have met before. Not in link battles.",
        "Cada movimiento dice su eficacia contra el rival: muy eficaz, eficaz, poco eficaz o no afecta. Con dos rivales, una etiqueta para cada uno. Solo con especies ya vistas antes. No en combates con otros jugadores.",
        "Chaque capacité dit son effet sur l'ennemi: super efficace, efficace, peu efficace ou sans effet. Avec deux ennemis, une étiquette chacun. Seulement pour les espèces déjà vues. Pas en combat à plusieurs.",
        "Ogni mossa dice l'effetto sul nemico: superefficace, efficace, poco efficace o nessun effetto. Con due nemici, un'etichetta ciascuno. Solo per le specie già incontrate. Non nelle lotte in collegamento.",
        "Cada golpe diz o efeito no inimigo: super efetivo, efetivo, pouco efetivo ou não afeta. Com dois inimigos, uma etiqueta para cada um. Só com espécies que você já enfrentou. Não vale contra outros jogadores.",
        "Jede Attacke nennt ihre Wirkung auf den Gegner: sehr effektiv, effektiv, wenig effektiv oder wirkungslos. Bei zwei Gegnern je ein Schild. Nur bei Arten, die du schon getroffen hast. Nicht in Linkkämpfen.",
        "わざが あいてに どれだけ きくか だします. ばつぐん, こうかあり, いまひとつ, こうかなし. あいてが 2ひきなら それぞれに だします. まえに であった ポケモンだけです. つうしんたいせんでは でません.")},

    /* WORLD > HELPERS */
    {"map_encounters", 0, CTR_TEXT(
        "Tapping the name under the MAP shows this area's wild Pokémon, a page for each way to meet them. Unseen ones are ???, caught ones have a Poké Ball.",
        "Al tocar el nombre bajo el MAPA se ven los Pokémon salvajes de la zona, una página por cada forma de encontrarlos. Los no vistos son ???, los capturados llevan una Poké Ball.",
        "Toucher le nom sous la CARTE montre les Pokémon sauvages de la zone, une page par façon de les trouver. Les non vus sont ???, les capturés ont une Poké Ball.",
        "Toccando il nome sotto la MAPPA si vedono i Pokémon selvatici della zona, una pagina per modo di incontrarli. Quelli non visti sono ???, i catturati hanno una Poké Ball.",
        "Tocar no nome sob o MAPA mostra os Pokémon selvagens da área, uma página para cada forma de encontrá-los. Os não vistos são ???, os capturados têm uma Poké Bola.",
        "Ein Tipp auf den Namen unter der KARTE zeigt die wilden Pokémon des Gebiets, eine Seite je Art der Begegnung. Ungesehene sind ???, gefangene haben einen Ball.",
        "マップの したの なまえに タッチすると この ばしょの やせいの ポケモンが みられます.")},
    {"repel_steps", 0, CTR_TEXT(
        "Shows under the MAP how many steps your Repel has left.",
        "Muestra bajo el MAPA los pasos que le quedan al Repelente.",
        "Affiche sous la CARTE les pas restants du Repousse.",
        "Mostra sotto la MAPPA i passi rimasti del Repellente.",
        "Mostra sob o MAPA os passos restantes do Repelente.",
        "Zeigt unter der KARTE die restlichen Schritte des Schutzes.",
        "マップの したに むしよけの のこりの ほすうを だします.")},
    {"repel_prompt", 0, CTR_TEXT(
        "When a Repel wears off, asks whether to use another one of the same kind.",
        "Cuando se acaba un Repelente, pregunta si quieres usar otro igual.",
        "Quand un Repousse s'arrête, propose d'en utiliser un autre du même type.",
        "Quando un Repellente finisce, chiede se usarne un altro uguale.",
        "Quando um Repelente acaba, pergunta se deseja usar outro igual.",
        "Wenn ein Schutz endet, fragt das Spiel, ob du noch einen gleichen benutzen willst.",
        "むしよけが きれた とき おなじ ものを また つかうか ききます.")},
    {"remote_pc", 0, CTR_TEXT(
        "Opens the PC boxes anywhere you could open the menu: press X, then R. Not during challenges such as the Elite Four or the Battle Frontier.",
        "Abre las cajas del PC donde puedas abrir el menú: pulsa X y luego R. No funciona en desafíos como el Alto Mando o el Frente Batalla.",
        "Ouvre les boîtes du PC partout où le menu s'ouvre: appuyez sur X, puis sur R. Pas pendant les défis comme le Conseil 4 ou la Zone de Combat.",
        "Apre i box del PC ovunque si possa aprire il menu: premi X, poi R. Non durante le sfide come i Superquattro o il Parco Lotta.",
        "Abre as caixas do PC onde o menu puder ser aberto: aperte X, depois R. Não funciona em desafios como a Elite dos Quatro ou a Fronteira de Batalha.",
        "Öffnet die PC-Boxen überall, wo das Menü aufgeht: Drücke X, dann R. Nicht bei Herausforderungen wie den Top Vier oder der Kampfzone.",
        "メニューが ひらける ところなら どこでも パソコンの ボックスを ひらけます. X の あとに R です. してんのうや バトルフロンティアの ちょうせんちゅうは つかえません.")},
    {"stat_changes", 0, CTR_TEXT(
        "The battle menu shows the stats raised, in red, or lowered, in blue, in this battle: the foe's at the top, your Pokémon's in the middle. Not in link battles.",
        "El menú de combate muestra las características subidas, en rojo, o bajadas, en azul: arriba las del rival, en medio las de tu Pokémon. No en combates con otros jugadores.",
        "Le menu de combat montre les stats montées, en rouge, ou baissées, en bleu: en haut celles de l'ennemi, au milieu celles de votre Pokémon. Pas en combat à plusieurs.",
        "Il menu di lotta mostra le statistiche aumentate, in rosso, o diminuite, in blu: in alto quelle del nemico, al centro quelle del tuo Pokémon. Non nelle lotte in collegamento.",
        "O menu de batalha mostra os atributos que subiram, em vermelho, ou caíram, em azul: em cima os do inimigo, no meio os do seu Pokémon. Não vale contra outros jogadores.",
        "Das Kampfmenü zeigt erhöhte Statuswerte in Rot und gesenkte in Blau: oben die des Gegners, in der Mitte die deines Pokémon. Nicht in Linkkämpfen.",
        "バトルの メニューに あがった のうりょくを あか, さがった のうりょくを あおで だします. うえが あいて, まんなかが じぶんの ポケモンです. つうしんたいせんでは でません.")},
    {"battle_turns", 0, CTR_TEXT(
        "The battle menu shows the weather and each side's Reflect, Light Screen and the like, with the turns left. Weather with no number does not end by itself. Not in link battles.",
        "El menú de combate muestra el clima y los efectos de cada lado, como Reflejo, con los turnos que quedan. El clima sin número no acaba solo. No en combates con otros jugadores.",
        "Le menu de combat montre la météo et les effets de chaque côté, comme Protection, avec les tours restants. Sans nombre, la météo ne finit pas seule. Pas en combat à plusieurs.",
        "Il menu di lotta mostra il meteo e gli effetti di ogni lato, come Riflesso, con i turni rimasti. Il meteo senza numero non finisce da solo. Non nelle lotte in collegamento.",
        "O menu de batalha mostra o clima e os efeitos de cada lado, como Refletir, com os turnos que faltam. Clima sem número não acaba sozinho. Não vale contra outros jogadores.",
        "Das Kampfmenü zeigt das Wetter und Effekte jeder Seite, etwa Reflektor, mit den übrigen Runden. Wetter ohne Zahl endet nicht von selbst. Nicht in Linkkämpfen.",
        "バトルの メニューに てんきや リフレクターなどの のこり ターンを だします. すうじの ない てんきは かってに おわりません. つうしんたいせんでは でません.")},

    /* WORLD > CLOCK */
    {"day_night", 0, CTR_TEXT(
        "AUTO: the light outdoors follows the hour of the game's clock, with dawn, dusk and night.",
        "AUTO: la luz exterior sigue la hora del reloj del juego, con amanecer, atardecer y noche.",
        "AUTO: la lumière extérieure suit l'heure de l'horloge du jeu, avec aube, crépuscule et nuit.",
        "AUTO: la luce all'aperto segue l'ora dell'orologio del gioco, con alba, tramonto e notte.",
        "AUTO: a luz ao ar livre segue a hora do relógio do jogo, com amanhecer, entardecer e noite.",
        "AUTO: Das Licht draußen folgt der Uhrzeit des Spiels, mit Morgen, Abend und Nacht.",
        "オートなら そとの あかるさが ゲームの とけいの じかんで かわります.")},
    {"clock_speed", 0, CTR_TEXT(
        "How fast the game's clock runs compared to real time. 24X: a whole day passes in an hour.",
        "Lo rápido que corre el reloj del juego respecto al tiempo real. 24X: un día entero pasa en una hora.",
        "La vitesse de l'horloge du jeu par rapport au temps réel. 24X: une journée passe en une heure.",
        "Quanto corre l'orologio del gioco rispetto al tempo reale. 24X: un giorno intero passa in un'ora.",
        "A velocidade do relógio do jogo em relação ao tempo real. 24X: um dia inteiro passa numa hora.",
        "Wie schnell die Spieluhr im Vergleich zur echten Zeit läuft. 24X: ein ganzer Tag in einer Stunde.",
        "ゲームの とけいの はやさです. 24X なら 1じかんで 1にち すぎます.")},
    {"show_clock", 0, CTR_TEXT(
        "Shows the game clock's speed, 1X to 120X, beside the time at the top of this screen, with or without DAY / NIGHT.",
        "Muestra la velocidad del reloj del juego, de 1X a 120X, junto a la hora arriba en esta pantalla, con o sin DÍA / NOCHE.",
        "Affiche la vitesse de l'horloge du jeu, de 1X à 120X, à côté de l'heure en haut de cet écran, avec ou sans JOUR / NUIT.",
        "Mostra la velocità dell'orologio del gioco, da 1X a 120X, accanto all'ora in alto su questo schermo, con o senza GIORNO / NOTTE.",
        "Mostra a velocidade do relógio do jogo, de 1X a 120X, ao lado da hora no alto desta tela, com ou sem DIA / NOITE.",
        "Zeigt das Tempo der Spieluhr, 1X bis 120X, neben der Uhrzeit oben auf diesem Bildschirm, mit oder ohne TAG / NACHT.",
        "この がめんの うえの じかんの よこに ゲームの とけいの はやさを だします.")},
    {"timed_encounters", 0, CTR_TEXT(
        "TIMED: the wild Pokémon change with the time of day, and some missing from Emerald come back. ORIGINAL: the game's own lists.",
        "POR HORARIO: los Pokémon salvajes cambian según la hora del día y vuelven algunos que faltaban en Esmeralda. ORIGINAL: las listas del juego.",
        "PAR HORAIRE: les Pokémon sauvages changent selon l'heure et certains absents d'Émeraude reviennent. ORIGINAL: les listes du jeu.",
        "PER ORARIO: i Pokémon selvatici cambiano con l'ora del giorno e tornano alcuni assenti in Smeraldo. ORIGINALE: le liste del gioco.",
        "POR HORÁRIO: os Pokémon selvagens mudam com a hora do dia e voltam alguns ausentes no Esmeralda. ORIGINAL: as listas do jogo.",
        "NACH UHRZEIT: Wilde Pokémon wechseln mit der Tageszeit, einige in Smaragd fehlende kehren zurück. ORIGINAL: die Listen des Spiels.",
        "じかんたい なら やせいの ポケモンが じかんで かわります. オリジナル は もとの ゲームと おなじです.")},
    {"clock_notice", 0, CTR_TEXT(
        "Shows a notice on the MAP when a save has no clock of its own and the 3DS clock is used instead. Tap it to hide it.",
        "Muestra un aviso en el MAPA cuando una partida no tiene reloj propio y se usa el de la 3DS. Tócalo para ocultarlo.",
        "Affiche un avis sur la CARTE quand une sauvegarde n'a pas d'horloge à elle et que celle de la 3DS est utilisée. Touchez-le pour le cacher.",
        "Mostra un avviso sulla MAPPA quando un salvataggio non ha un suo orologio e si usa quello della 3DS. Toccalo per nasconderlo.",
        "Mostra um aviso no MAPA quando um jogo salvo não tem relógio próprio e o do 3DS é usado. Toque nele para ocultar.",
        "Zeigt einen Hinweis auf der KARTE, wenn ein Spielstand keine eigene Uhr hat und die 3DS-Uhr genutzt wird. Antippen zum Ausblenden.",
        "セーブに とけいが なく 3DS の とけいを つかう とき マップに おしらせを だします.")},
    {"clock_sync", 0, CTR_TEXT(
        "Sets the game's clock to the 3DS clock and its speed back to 1X. Save the game to keep it.",
        "Pone el reloj del juego en la hora de la 3DS y su velocidad otra vez en 1X. Guarda la partida para conservarlo.",
        "Règle l'horloge du jeu sur celle de la 3DS et remet sa vitesse à 1X. Sauvegardez pour le garder.",
        "Regola l'orologio del gioco su quello della 3DS e riporta la velocità a 1X. Salva per mantenerlo.",
        "Acerta o relógio do jogo pelo do 3DS e volta a velocidade a 1X. Salve o jogo para manter.",
        "Stellt die Spieluhr auf die 3DS-Uhr und ihr Tempo zurück auf 1X. Speichern, um es zu behalten.",
        "ゲームの とけいを 3DS の とけいに あわせ はやさを 1X に もどします. セーブで ほぞんします.")},

    /* GAME > RULES */
    {"move_split", 0, CTR_TEXT(
        "Each move is physical or special by itself, as from the fourth generation on, instead of by its type. Changes some trainers' moves and most sets of the Battle Frontier.",
        "Cada movimiento es físico o especial por sí mismo, como desde la cuarta generación, y no según su tipo. Cambia movimientos de algunos entrenadores y de la mayoría de Pokémon del Frente Batalla.",
        "Chaque capacité est physique ou spéciale en elle-même, comme depuis la 4e génération, et non selon son type. Change des capacités de certains Dresseurs et de la plupart des Pokémon de la Zone de Combat.",
        "Ogni mossa è fisica o speciale di per sé, come dalla quarta generazione, e non in base al tipo. Cambia mosse di alcuni Allenatori e di gran parte dei Pokémon del Parco Lotta.",
        "Cada golpe é físico ou especial por si mesmo, como a partir da quarta geração, e não pelo tipo. Muda golpes de alguns treinadores e da maioria dos Pokémon da Fronteira de Batalha.",
        "Jede Attacke ist für sich physisch oder speziell, wie ab der vierten Generation, nicht nach ihrem Typ. Ändert Attacken einiger Trainer und der meisten Pokémon der Kampfzone.",
        "わざの ぶつりと とくしゅが タイプでは なく わざごとに きまります. だい4せだいと おなじです. トレーナーの いちぶと フロンティアの おおくの わざも かわります.")},
    {"status_immunity", 0, CTR_TEXT(
        "Electric types and Lightning Rod prevent paralysis. Original rules in link and Battle Frontier battles and replays.",
        "El tipo Eléctrico y Pararrayos evitan la parálisis. Reglas originales en combates de enlace, Frente Batalla y repeticiones.",
        "Le type Électrik et Paratonnerre empêchent la paralysie. Règles d'origine en liaison, Zone de Combat et rediffusions.",
        "Il tipo Elettro e Parafulmine evitano la paralisi. Regole originali nelle lotte in collegamento, Parco Lotta e replay.",
        "O tipo Elétrico e Para-Raios evitam a paralisia. Regras originais em batalhas via conexão, Fronteira e replays.",
        "Elektro-Typen und Blitzfänger verhindern Paralyse. Originalregeln in Link-Kämpfen, Kampfzone und Wiederholungen.",
        "でんきタイプと ひらいしんは まひしません. つうしん  フロンティア  リプレイは もとの ルールです.")},
    {"ivs_evs", 0, CTR_TEXT(
        "In a Pokémon's summary, tap its stats to see its IVs and EVs.",
        "En el resumen de un Pokémon, toca sus características para ver sus IV y EV.",
        "Dans le résumé d'un Pokémon, touchez ses stats pour voir ses IV et EV.",
        "Nel riepilogo di un Pokémon, tocca le statistiche per vedere IV ed EV.",
        "No resumo de um Pokémon, toque nos atributos para ver IVs e EVs.",
        "In der Pokémon-Übersicht die Werte antippen, um IS und FP zu sehen.",
        "ポケモンの ステータスに タッチすると こたいちと どりょくちが みられます.")},
    {"infinite_tms", 0, CTR_TEXT(
        "TMs are not used up when taught.",
        "Las MT no se gastan al enseñarlas.",
        "Les CT ne s'usent pas quand on les apprend.",
        "Le MT non si consumano quando vengono insegnate.",
        "As MTs não se gastam ao ensinar.",
        "TMs werden beim Lehren nicht verbraucht.",
        "わざマシンを つかっても なくなりません.")},
    {"no_match_calls", 0, CTR_TEXT(
        "Registered Trainers no longer call to chat while you walk. The story's calls still come, and you can still call them from the PokéNav.",
        "Los entrenadores registrados ya no llaman para charlar mientras caminas. Las llamadas de la historia siguen llegando y aún puedes llamarlos desde el PokéNav.",
        "Les Dresseurs enregistrés n'appellent plus pour bavarder pendant la marche. Les appels de l'histoire arrivent toujours, et le PokéNav permet encore de les appeler.",
        "Gli Allenatori registrati non chiamano più per chiacchierare mentre cammini. Le chiamate della storia arrivano ancora e puoi sempre chiamarli dal PokéNav.",
        "Os treinadores registrados não ligam mais para bater papo enquanto você anda. As ligações da história continuam, e você ainda pode ligar para eles pelo PokéNav.",
        "Registrierte Trainer rufen unterwegs nicht mehr zum Plaudern an. Die Anrufe der Geschichte kommen weiter, und du kannst sie im PokéNav anrufen.",
        "あるいているとき トレーナーから でんわが きません. おはなしの でんわは きます. ポケナビから かけることは できます.")},
    {"move_item", 0, CTR_TEXT(
        "Adds MOVE to the ITEM menu of a Pokémon holding one: choose another of the party to give it to. If that one holds an item too, they change places.",
        "Añade MOVER al menú OBJETO de un Pokémon que lleva uno: elige a quién del equipo dárselo. Si ese también lleva un objeto, se intercambian.",
        "Ajoute BOUGER au menu OBJET d'un Pokémon qui en tient un : choisissez à qui de l'équipe le donner. S'il tient aussi un objet, ils sont échangés.",
        "Aggiunge SPOSTA al menu STRUM. di un Pokémon che ne tiene uno: scegli a chi della squadra darlo. Se anche lui ne ha uno, vengono scambiati.",
        "Põe TROCAR no menu ITEM de um Pokémon que segura um: escolha para quem da equipe ele vai. Se esse também segura um item, os dois trocam de lugar.",
        "Fügt dem ITEM-Menü eines Pokémon, das eines trägt, TAUSCH hinzu: Wähle, wer im Team es bekommt. Trägt es auch eines, werden beide getauscht.",
        "どうぐを もった ポケモンの メニューに うごかすが ふえます. てもちの ほかの ポケモンに わたせます. あいても もっていたら いれかわります.")},
    {"release_item", 0, CTR_TEXT(
        "The item held by a Pokémon you release in the PC goes to the Bag, or to the PC's items if the Bag is full. If both are full it is still lost, as in the original.",
        "El objeto que lleva un Pokémon que liberas en el PC va a la mochila, o a los objetos del PC si está llena. Si ambos están llenos se pierde, como en el original.",
        "L'objet tenu par un Pokémon relâché dans le PC va dans le sac, ou dans les objets du PC si le sac est plein. Si les deux sont pleins, il est perdu, comme dans l'original.",
        "Lo strumento di un Pokémon liberato nel PC va nella borsa, o tra gli strumenti del PC se è piena. Se sono pieni entrambi va perso, come nell'originale.",
        "O item que um Pokémon solto no PC estava segurando vai para a Bolsa, ou para os itens do PC se ela estiver cheia. Se os dois estiverem cheios ele se perde, como no original.",
        "Das Item eines im PC freigelassenen Pokémon kommt in den Beutel, oder zu den Items im PC, wenn der Beutel voll ist. Sind beide voll, geht es verloren wie im Original.",
        "パソコンで にがした ポケモンの どうぐが バッグに もどります. バッグが いっぱいなら パソコンに はいります. どちらも いっぱいなら なくなります.")},
    {"pickup_notice", 0, CTR_TEXT(
        "Back on the map after a battle, a notice says which Pokémon found an item with Pickup, and which item. In the original it is found in silence.",
        "Al volver al mapa tras un combate, un aviso dice qué Pokémon encontró un objeto con Recogida y cuál. En el original lo encuentra sin avisar.",
        "De retour sur la carte après un combat, un avis indique quel Pokémon a trouvé un objet avec Ramassage, et lequel. Dans l'original, rien ne le dit.",
        "Tornati sulla mappa dopo una lotta, un avviso dice quale Pokémon ha trovato uno strumento con Raccolta, e quale. Nell'originale non viene detto.",
        "De volta ao mapa depois da batalha, um aviso mostra qual Pokémon achou um item com a habilidade Pegar, e qual item. No original ele acha sem avisar.",
        "Nach dem Kampf zeigt ein Hinweis auf der Karte, welches Pokémon mit Mitnahme ein Item gefunden hat, und welches. Im Original bleibt das unerwähnt.",
        "せんとうの あと マップに もどると ものひろいで どうぐを ひろった ポケモンと その どうぐを おしえます.")},
    {"berry_list", 0, CTR_TEXT(
        "Tap the place's name over the map to see the berry trees you have come across: the route, the berry, and whether it is ready or in how many hours it will be.",
        "Toca el nombre del lugar sobre el mapa para ver los árboles de bayas que ya encontraste: la ruta, la baya y si está lista o en cuántas horas lo estará.",
        "Touchez le nom du lieu au-dessus de la carte pour voir les arbres à baies déjà croisés : la route, la baie, et si elle est prête ou dans combien d'heures.",
        "Tocca il nome del luogo sopra la mappa per vedere gli alberi di bacche già incontrati: il percorso, la bacca e se è pronta o tra quante ore lo sarà.",
        "Toque no nome do lugar em cima do mapa para ver as árvores de frutas que você já encontrou: a rota, a fruta e se está pronta ou em quantas horas ficará.",
        "Tippe auf den Ortsnamen über der Karte, um die schon gefundenen Beerenbäume zu sehen: die Route, die Beere und ob sie reif ist oder in wie vielen Stunden.",
        "マップの うえの ばしょの なまえを タッチすると みつけた きのみの きが みえます. どこの なんの きのみか あと なんじかんで みのるか わかります.")},
    {"no_field_poison", 0, CTR_TEXT(
        "A poisoned Pokémon loses no HP while you walk, only in battle. Battle facilities keep the original rule.",
        "Un Pokémon envenenado no pierde PS al andar, solo en combate. Las instalaciones de combate siguen la regla original.",
        "Un Pokémon empoisonné ne perd pas de PV en marchant, seulement en combat. Les zones de combat gardent la règle d'origine.",
        "Un Pokémon avvelenato non perde PS camminando, solo in lotta. Le strutture di lotta mantengono la regola originale.",
        "Um Pokémon envenenado não perde PS enquanto você anda, só em batalha. Os desafios de batalha seguem a regra original.",
        "Ein vergiftetes Pokémon verliert beim Gehen keine KP, nur im Kampf. In Kampfeinrichtungen gilt die alte Regel.",
        "どくの ポケモンは あるいても HPが へりません. せんとうちゅうだけ へります. バトルしせつは もとの ままです.")},
    {"catch_swap", 0, CTR_TEXT(
        "With a full party, a catch asks whether to send one of your Pokémon to the PC and keep the new one. Not one holding Mail, nor the only one with Surf or Dive.",
        "Con el equipo lleno, al capturar puedes enviar uno de tus Pokémon al PC y quedarte el nuevo. No uno con Carta ni el único con Surf o Buceo.",
        "Équipe pleine, une capture propose d'envoyer un de vos Pokémon au PC et de garder le nouveau. Pas s'il tient une Lettre ou est seul à savoir Surf ou Plongée.",
        "A squadra piena, dopo una cattura puoi mandare un tuo Pokémon nel PC e tenere il nuovo. Non uno con Messaggio né l'unico con Surf o Sub.",
        "Com a equipe cheia, a captura pergunta se você quer mandar um dos seus para o PC e ficar com o novo. Quem segura CARTA, ou é o único com SURFAR ou MERGULHO, não pode ir.",
        "Ist das Team voll, kannst du beim Fang ein Pokémon auf den PC schicken und das neue behalten. Nicht eines mit Brief oder das einzige mit Surfer oder Taucher.",
        "てもちが いっぱいの とき, つかまえた ポケモンと てもちを いれかえられます. メールを もつ ポケモンなどは えらべません.")},

    /* GAME > EXP */
    {"exp_catch", 0, CTR_TEXT(
        "Catching a wild Pokémon gives EXP as if you had defeated it.",
        "Capturar un Pokémon salvaje da EXP como si lo hubieras derrotado.",
        "Capturer un Pokémon sauvage donne de l'EXP. comme si vous l'aviez vaincu.",
        "Catturare un Pokémon selvatico dà ESP. come se lo avessi sconfitto.",
        "Capturar um Pokémon selvagem dá EXP como se o tivesse derrotado.",
        "Das Fangen eines wilden Pokémon gibt EP, als hättest du es besiegt.",
        "やせいの ポケモンを つかまえても たおした ときと おなじ けいけんちが もらえます.")},
    {"exp_share", 0, CTR_TEXT(
        "The whole party gets EXP from each battle. GEN VI: full EXP for those who fought, half for the rest. BALANCED: those who fought share the EXP, the rest share half.",
        "Todo el equipo recibe EXP en cada combate. GEN. VI: EXP completa para quien luchó y la mitad para el resto. EQUILIBRADO: quienes lucharon reparten la EXP y el resto, la mitad.",
        "Toute l'équipe gagne de l'EXP. à chaque combat. GÉN. VI: EXP. complète pour ceux qui ont combattu, moitié pour les autres. ÉQUILIBRÉ: les combattants se partagent l'EXP., les autres la moitié.",
        "Tutta la squadra riceve ESP. in ogni lotta. GEN. VI: ESP. piena a chi ha lottato e metà agli altri. BILANCIATO: chi ha lottato divide l'ESP., gli altri ne dividono metà.",
        "Toda a equipe ganha EXP em cada batalha. GER. VI: EXP completa para quem lutou e metade para o resto. EQUILIBRADO: quem lutou divide a EXP e o resto divide metade.",
        "Das ganze Team erhält EP in jedem Kampf. GEN. VI: volle EP für Kämpfer, die Hälfte für den Rest. AUSGEWOGEN: Kämpfer teilen die EP, der Rest teilt die Hälfte.",
        "バトルの けいけんちを てもち みんなが もらえます. だい6せだい は でた ポケモンに ぜんぶ ほかは はんぶん です.")},
    {"trade_evo", 0, CTR_TEXT(
        "Pokémon that evolve by trading evolve at level 40 instead.",
        "Los Pokémon que evolucionan por intercambio evolucionan al nivel 40.",
        "Les Pokémon qui évoluent par échange évoluent au niveau 40.",
        "I Pokémon che si evolvono con lo scambio si evolvono al livello 40.",
        "Pokémon que evoluem por troca evoluem no nível 40.",
        "Pokémon, die sich durch Tausch entwickeln, entwickeln sich mit Level 40.",
        "こうかんで しんかする ポケモンが レベル40で しんかします.")},

    /* GAME > NUZLOCKE, RANDOMIZER */
    {CTR_NUZLOCKE_KEY, 0, CTR_TEXT(
        "Records your Nuzlocke challenge: the first encounter of each area and the fallen Pokémon, with the next level cap. Its menu is in the bottom bar.",
        "Registra tu reto Nuzlocke: el primer encuentro de cada zona y los Pokémon caídos, con el siguiente nivel máximo. Su menú está en la barra de abajo.",
        "Suit votre défi Nuzlocke: la première rencontre de chaque zone et les Pokémon tombés, avec le prochain niveau max. Son menu est dans la barre du bas.",
        "Registra la sfida Nuzlocke: il primo incontro di ogni zona e i Pokémon caduti, con il prossimo livello massimo. Il suo menu è nella barra in basso.",
        "Registra seu desafio Nuzlocke: o primeiro encontro de cada área e os Pokémon caídos, com o próximo nível máximo. O menu fica na barra de baixo.",
        "Protokolliert deine Nuzlocke-Challenge: die erste Begegnung jedes Gebiets und gefallene Pokémon, mit der nächsten Level-Grenze. Das Menü ist in der unteren Leiste.",
        "ナズロックの きろくです. ばしょごとの さいしょの であいと ひんしの ポケモンを きろくします. メニューは したの バーです.")},
    {"rand_wild", 0, CTR_TEXT(
        "Wild Pokémon are replaced by random species, chosen by the seed.",
        "Los Pokémon salvajes se cambian por especies al azar, elegidas según la semilla.",
        "Les Pokémon sauvages sont remplacés par des espèces aléatoires, selon la graine.",
        "I Pokémon selvatici sono sostituiti da specie casuali, scelte in base al seme.",
        "Os Pokémon selvagens são trocados por espécies aleatórias, escolhidas pela semente.",
        "Wilde Pokémon werden durch zufällige Arten ersetzt, bestimmt durch den Seed.",
        "やせいの ポケモンが シードで きまる ランダムな しゅるいに なります.")},
    {"rand_starters", 0, CTR_TEXT(
        "The three Pokémon Professor Birch offers are random species.",
        "Los tres Pokémon que ofrece el Profesor Abedul son especies al azar.",
        "Les trois Pokémon proposés par le Prof. Seko sont aléatoires.",
        "I tre Pokémon offerti dal Prof. Birch sono casuali.",
        "Os três Pokémon oferecidos pelo Professor Birch são aleatórios.",
        "Die drei Pokémon von Professor Birk sind zufällig.",
        "オダマキはかせの 3びきの ポケモンが ランダムに なります.")},
    {"rand_trainers", 0, CTR_TEXT(
        "Trainers use random species, chosen by the seed.",
        "Los entrenadores usan especies al azar, elegidas según la semilla.",
        "Les dresseurs utilisent des espèces aléatoires, selon la graine.",
        "Gli allenatori usano specie casuali, scelte in base al seme.",
        "Os treinadores usam espécies aleatórias, escolhidas pela semente.",
        "Trainer setzen zufällige Arten ein, bestimmt durch den Seed.",
        "トレーナーの ポケモンが シードで きまる ランダムな しゅるいに なります.")},
    {"rand_seed", 0, CTR_TEXT(
        "The number every random choice comes from: the same seed always gives the same species. Share it to play the same randomized game.",
        "El número del que salen todas las elecciones al azar: la misma semilla da siempre las mismas especies. Compártela para jugar la misma partida aleatoria.",
        "Le nombre dont viennent tous les choix aléatoires: la même graine donne toujours les mêmes espèces. Partagez-la pour jouer la même partie.",
        "Il numero da cui nascono tutte le scelte casuali: lo stesso seme dà sempre le stesse specie. Condividilo per giocare la stessa partita.",
        "O número de onde vêm todas as escolhas aleatórias: a mesma semente sempre dá as mesmas espécies. Compartilhe para jogar a mesma partida.",
        "Die Zahl, aus der alle Zufallswahlen kommen: Derselbe Seed ergibt immer dieselben Arten. Teile ihn, um dasselbe Spiel zu spielen.",
        "ランダムの もとに なる かずです. おなじ シードなら いつも おなじ ポケモンに なります.")},
    {"rand_new_seed", 0, CTR_TEXT(
        "Picks a new random seed.",
        "Elige una semilla nueva al azar.",
        "Choisit une nouvelle graine au hasard.",
        "Sceglie un nuovo seme a caso.",
        "Escolhe uma nova semente ao acaso.",
        "Wählt einen neuen zufälligen Seed.",
        "あたらしい シードを ランダムに きめます.")},

    /* CHEATS */
    {"encounter_rate", 0, CTR_TEXT(
        "How often wild Pokémon appear in grass, caves and water. OFF: none at all.",
        "Frecuencia de los Pokémon salvajes en la hierba, las cuevas y el agua. NO: ninguno.",
        "Fréquence des Pokémon sauvages dans l'herbe, les grottes et l'eau. NON: aucun.",
        "Frequenza dei Pokémon selvatici in erba, grotte e acqua. NO: nessuno.",
        "Frequência de Pokémon selvagens na grama, cavernas e água. NENHUM: nenhum.",
        "Wie oft wilde Pokémon in Gras, Höhlen und Wasser erscheinen. AUS: gar keine.",
        "くさむら どうくつ みずで やせいの ポケモンが でる わりあいです. オフ なら でません.")},
    {"shiny_odds", 0, CTR_TEXT(
        "The chance that a wild Pokémon is shiny. The original is 1/8192.",
        "Probabilidad de que un Pokémon salvaje sea variocolor. La original es 1/8192.",
        "La chance qu'un Pokémon sauvage soit chromatique. L'originale est 1/8192.",
        "La probabilità che un Pokémon selvatico sia shiny. L'originale è 1/8192.",
        "A chance de um Pokémon selvagem ser shiny. A original é 1/8192.",
        "Die Chance, dass ein wildes Pokémon schillernd ist. Original: 1/8192.",
        "やせいの ポケモンが いろちがいに なる かくりつです. もとは 1/8192 です.")},
    {"always_catch", 0, CTR_TEXT(
        "Every Poké Ball thrown at a wild Pokémon catches it.",
        "Toda Poké Ball lanzada a un Pokémon salvaje lo captura.",
        "Chaque Poké Ball lancée sur un Pokémon sauvage le capture.",
        "Ogni Poké Ball lanciata a un Pokémon selvatico lo cattura.",
        "Toda Poké Bola lançada num Pokémon selvagem o captura.",
        "Jeder Ball, der auf ein wildes Pokémon geworfen wird, fängt es.",
        "やせいの ポケモンに なげた ボールで かならず つかまえられます.")},
    {"instant_victory", 0, CTR_TEXT(
        "As each turn starts an opponent faints, with EXP and money as usual. Not in link, recorded or Safari Zone battles.",
        "Al empezar cada turno se debilita un rival, con EXP y dinero normales. No funciona en combates por cable, grabados ni en la Zona Safari.",
        "Au début de chaque tour un adversaire est K.O., avec EXP. et argent normaux. Pas en combat en link, enregistré ni au Parc Safari.",
        "All'inizio di ogni turno un avversario va K.O., con ESP. e soldi normali. Non nelle lotte in link, registrate o nella Zona Safari.",
        "No início de cada turno um adversário desmaia, com EXP e dinheiro normais. Não vale em batalhas por cabo, gravadas ou na Zona de Safári.",
        "Zu Beginn jeder Runde wird ein Gegner besiegt, mit EP und Geld wie üblich. Nicht in Link-, aufgezeichneten oder Safari-Kämpfen.",
        "ターンの はじめに あいてが ひんしに なります. けいけんちと おかねは ふつうに もらえます.")},
    {"fast_eggs", 0, CTR_TEXT(
        "With an Egg in your party, one hatches every 5 steps.",
        "Con un Huevo en el equipo, eclosiona uno cada 5 pasos.",
        "Avec un Oeuf dans l'équipe, un éclot tous les 5 pas.",
        "Con un Uovo in squadra, se ne schiude uno ogni 5 passi.",
        "Com um Ovo na equipe, um choca a cada 5 passos.",
        "Mit einem Ei im Team schlüpft alle 5 Schritte eines.",
        "てもちに タマゴが あると 5ほ ごとに かえります.")},
    {"infinite_money", 0, CTR_TEXT(
        "Your money is always back at the most you can carry.",
        "Tu dinero vuelve siempre al máximo que puedes llevar.",
        "Votre argent revient toujours au maximum possible.",
        "I tuoi soldi tornano sempre al massimo possibile.",
        "Seu dinheiro volta sempre ao máximo que pode levar.",
        "Dein Geld steht immer wieder auf dem Höchstbetrag.",
        "おかねが いつも さいだいに もどります.")},
    {"dex_hoenn", 0, CTR_TEXT(
        "Marks every Pokémon of the Hoenn Pokédex as seen and caught. Saving the game makes it permanent.",
        "Marca todos los Pokémon de la Pokédex de Hoenn como vistos y capturados. Si guardas la partida, es permanente.",
        "Marque tous les Pokémon du Pokédex de Hoenn comme vus et capturés. Sauvegarder le rend permanent.",
        "Segna tutti i Pokémon del Pokédex di Hoenn come visti e catturati. Salvando diventa permanente.",
        "Marca todos os Pokémon da Pokédex de Hoenn como vistos e capturados. Salvar o jogo torna permanente.",
        "Markiert alle Pokémon des Hoenn-Pokédex als gesehen und gefangen. Nach dem Speichern ist es dauerhaft.",
        "ホウエンずかんの ポケモンを ぜんぶ みつけて つかまえた ことに します. セーブすると もどせません.")},
    {"dex_national_on", 0, CTR_TEXT(
        "Unlocks the National Pokédex. Saving the game makes it permanent.",
        "Desbloquea la Pokédex Nacional. Si guardas la partida, es permanente.",
        "Débloque le Pokédex National. Sauvegarder le rend permanent.",
        "Sblocca il Pokédex Nazionale. Salvando diventa permanente.",
        "Desbloqueia a Pokédex Nacional. Salvar o jogo torna permanente.",
        "Schaltet den Nationalen Pokédex frei. Nach dem Speichern ist es dauerhaft.",
        "ぜんこくずかんを つかえるように します. セーブすると もどせません.")},
    {"dex_national", 0, CTR_TEXT(
        "Unlocks the National Pokédex and marks all its Pokémon as seen and caught. Saving the game makes it permanent.",
        "Desbloquea la Pokédex Nacional y marca todos sus Pokémon como vistos y capturados. Si guardas la partida, es permanente.",
        "Débloque le Pokédex National et marque tous ses Pokémon comme vus et capturés. Sauvegarder le rend permanent.",
        "Sblocca il Pokédex Nazionale e segna tutti i suoi Pokémon come visti e catturati. Salvando diventa permanente.",
        "Desbloqueia a Pokédex Nacional e marca todos os seus Pokémon como vistos e capturados. Salvar o jogo torna permanente.",
        "Schaltet den Nationalen Pokédex frei und markiert alle Pokémon als gesehen und gefangen. Nach dem Speichern ist es dauerhaft.",
        "ぜんこくずかんを つかえるように して ぜんぶ つかまえた ことに します. セーブすると もどせません.")},
    {"give_pocket", 0, CTR_TEXT(
        "The bag pocket to choose the item from.",
        "El bolsillo de la mochila del que elegir el objeto.",
        "La poche du sac où choisir l'objet.",
        "La tasca della borsa da cui scegliere lo strumento.",
        "O bolso da bolsa de onde escolher o item.",
        "Die Beuteltasche, aus der das Item gewählt wird.",
        "どうぐを えらぶ バッグの ポケットです.")},
    {"give_item", 0, CTR_TEXT(
        "The item you will receive.",
        "El objeto que vas a recibir.",
        "L'objet que vous allez recevoir.",
        "Lo strumento che riceverai.",
        "O item que você vai receber.",
        "Das Item, das du erhältst.",
        "もらう どうぐです.")},
    {"give_count", 0, CTR_TEXT(
        "How many you will receive. Key items come one at a time.",
        "Cuántos vas a recibir. Los objetos clave se dan de uno en uno.",
        "Combien vous allez en recevoir. Les objets rares viennent un par un.",
        "Quanti ne riceverai. Gli strumenti base arrivano uno alla volta.",
        "Quantos você vai receber. Itens chave vêm um de cada vez.",
        "Wie viele du erhältst. Basis-Items gibt es nur einzeln.",
        "もらう かずです. たいせつな どうぐは 1つずつ です.")},
    {"give_now", 0, CTR_TEXT(
        "Puts the chosen items in your bag, if there is room.",
        "Mete los objetos elegidos en tu mochila, si caben.",
        "Met les objets choisis dans votre sac, s'il y a de la place.",
        "Mette gli strumenti scelti nella borsa, se c'è spazio.",
        "Coloca os itens escolhidos na bolsa, se houver espaço.",
        "Legt die gewählten Items in deinen Beutel, wenn Platz ist.",
        "えらんだ どうぐを バッグに いれます.")},
};

#ifdef CTR_STEREO_BATTLE
/* 3D > POKéMON (experimental, 3ds_stereo_battle.c). */
static const OptHelp sOptHelpStereo[] = {
    {"battle_mon_3d", 0, CTR_TEXT(
        "EXPERIMENTAL. Battle Pokémon in depth planes for the 3D slider, from the depth data this build carries. Pokémon without data keep their flat sprite.",
        "EXPERIMENTAL. Los Pokémon de los combates se dibujan en planos de profundidad para el regulador 3D, con los datos de profundidad de esta versión. Los que no tienen datos siguen planos.",
        "EXPÉRIMENTAL. Les Pokémon en combat sont dessinés en plans de profondeur pour le curseur 3D, avec les données de profondeur de cette version. Ceux sans données restent plats.",
        "SPERIMENTALE. I Pokémon in lotta sono disegnati su piani di profondità per il cursore 3D, con i dati di profondità di questa versione. Quelli senza dati restano piatti.",
        "EXPERIMENTAL. Os Pokémon das batalhas são desenhados em planos de profundidade para o controle 3D, com os dados de profundidade desta versão. Os sem dados continuam planos.",
        "EXPERIMENTELL. Pokémon im Kampf werden in Tiefenebenen für den 3D-Regler gezeichnet, aus den Tiefendaten dieser Version. Pokémon ohne Daten bleiben flach.",
        "じっけんてき. バトルの ポケモンを 3D ボリュームで りったいに みせます. おくゆきの データが ない ポケモンは ひらたい ままです.")},
};
static const char *const sStereoExperimental = CTR_TEXT("EXPERIMENTAL", "EXPERIMENTAL", "EXPÉRIMENTAL", "SPERIMENTALE",
                                                        "EXPERIMENTAL", "EXPERIMENTELL", "じっけんてき");
static const char *const sStereoNote = CTR_TEXT(
    "Sprites adapted by the community: not every Pokémon has one yet. May hurt performance on Old 3DS.",
    "Sprites adaptados por la comunidad: aún no están todos los Pokémon. Puede bajar el rendimiento en Old 3DS.",
    "Sprites adaptés par la communauté: tous les Pokémon ne sont pas encore prêts. Peut ralentir une Old 3DS.",
    "Sprite adattati dalla comunità: non ci sono ancora tutti i Pokémon. Può rallentare una Old 3DS.",
    "Sprites adaptados pela comunidade: ainda não estão todos os Pokémon. Pode reduzir o desempenho no Old 3DS.",
    "Von der Community angepasste Sprites: noch nicht alle Pokémon. Kann einen Old 3DS verlangsamen.",
    "コミュニティが つくっている データで まだ すべての ポケモンは ありません. Old 3DS では おもく なる ことが あります.");
#endif

/* The windows' own words. */
static const char *const sHelpCheatsOn = CTR_TEXT(
    "You found the hidden CHEATS tab. Tap GENERAL seven times again to hide it.",
    "Has descubierto la pestaña oculta TRUCOS. Toca GENERAL siete veces otra vez para ocultarla.",
    "Vous avez trouvé l'onglet caché ASTUCES. Touchez GÉNÉRAL sept fois pour le cacher.",
    "Hai scoperto la scheda nascosta TRUCCHI. Tocca GENERALE sette volte per nasconderla.",
    "Você descobriu a aba oculta TRAPAÇAS. Toque em GERAL sete vezes para ocultá-la.",
    "Du hast den versteckten Reiter CHEATS entdeckt. Tippe noch siebenmal auf ALLGEMEIN, um ihn zu verbergen.",
    "かくれた チート タブを みつけました. もう いちど ぜんぱんに 7かい タッチすると かくれます.");
static const char *const sHelpCheatsOff = CTR_TEXT(
    "The CHEATS tab is hidden again. Cheats you turned on keep working.",
    "La pestaña TRUCOS vuelve a estar oculta. Los trucos que activaste siguen funcionando.",
    "L'onglet ASTUCES est de nouveau caché. Les astuces activées restent actives.",
    "La scheda TRUCCHI è di nuovo nascosta. I trucchi attivati continuano a funzionare.",
    "A aba TRAPAÇAS está oculta de novo. As trapaças ativadas continuam funcionando.",
    "Der Reiter CHEATS ist wieder versteckt. Eingeschaltete Cheats bleiben aktiv.",
    "チート タブを また かくしました. オンの チートは そのままです.");
static const char *const sHelpConfirmTitle = CTR_TEXT("CANNOT BE UNDONE", "IRREVERSIBLE", "IRRÉVERSIBLE", "IRREVERSIBILE",
                                                 "IRREVERSÍVEL", "UNUMKEHRBAR", "もとに もどせません");
static const char *const sHelpConfirm = CTR_TEXT(
    "This change to the Pokédex cannot be undone once you save the game. Continue?",
    "Este cambio en la Pokédex no se puede deshacer si guardas la partida. ¿Continuar?",
    "Ce changement du Pokédex ne pourra pas être annulé si vous sauvegardez. Continuer?",
    "Questa modifica al Pokédex non si potrà annullare se salvi la partita. Continuare?",
    "Esta mudança na Pokédex não poderá ser desfeita se você salvar o jogo. Continuar?",
    "Diese Änderung am Pokédex lässt sich nach dem Speichern nicht rückgängig machen. Fortfahren?",
    "セーブすると この ずかんの へんこうは もとに もどせません. よろしいですか?");
static const char *const sHelpAccept = CTR_TEXT("ACCEPT", "ACEPTAR", "ACCEPTER", "ACCETTA", "ACEITAR", "OK", "OK");
static const char *const sHelpCancel = CTR_TEXT("CANCEL", "CANCELAR", "ANNULER", "ANNULLA", "VOLTAR", "ABBRECHEN", "やめる");
static const char *const sHelpClose = CTR_TEXT("CLOSE", "CERRAR", "FERMER", "CHIUDI", "FECHAR", "SCHLIESSEN", "とじる");
