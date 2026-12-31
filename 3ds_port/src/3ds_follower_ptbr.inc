/*
 * What the follower Pokémon does when the player talks to it, in Brazilian
 * Portuguese: this project's own writing (HeartGold and SoulSilver were never
 * published in Portuguese). Included by 3ds_follower_ptbr.c.
 *
 * MSG(number, text): the number is HeartGold/SoulSilver's, the one the lists
 * of src/follower_mon.c name; the groups below are those lists. In a text:
 *
 *   {MON}     o nome do POKéMON (sem artigo: pode ser qualquer um)
 *   {PLAYER}  o nome do jogador ou da jogadora (sem marcar o gênero)
 *   {ITEM}    o nome de um item (sem artigo)
 *   {P}       a página nova: a caixa se limpa depois do botão A
 *
 * The game breaks the lines itself: no \n here. The words follow
 * tools/locales/pt_br/GLOSSARIO.md. tests/follower_text_test.py checks that
 * no message in use is missing and that every letter has its glyph.
 */

/* O POKéMON achou um item: a pergunta (SIM/NÃO), o "não" e o "sim". */
MSG(0, "Ué? {MON} está segurando alguma coisa…{P}Quer pegar?")
MSG(1, "{MON} parece feliz com o que encontrou!")
MSG(3, "{MON} entregou o achado pra você com alegria!")

/* sMsgHappy: gosta muito de você. */
MSG(18, "{MON} está muito feliz!")
MSG(20, "{MON} parece adorar ficar bem pertinho de você!")
MSG(21, "Dá pra ver a felicidade de {MON}!")
MSG(22, "{MON} mal consegue conter a empolgação!")
MSG(24, "{MON} está feliz da vida!")
MSG(29, "{MON} parece muito contente!")
MSG(48, "{MON} acompanha você passo a passo!")
MSG(49, "{MON} parece querer brincar com {PLAYER}!")
MSG(50, "{MON} olha pra você com adoração!")
MSG(52, "{MON} está pulando de alegria!")
MSG(53, "{MON} se aconchega em você com alegria!")
MSG(54, "{MON} tem uma cara muito feliz!")
MSG(55, "{MON} parece adorar passear com você!")
MSG(59, "{MON} se virou pra você e sorriu!")
MSG(61, "{MON} anda por aí aos saltinhos, feliz da vida!")
MSG(62, "{MON} parece muito feliz!")
MSG(63, "{MON} pula pra lá e pra cá sem nenhuma preocupação!")
MSG(64, "{MON} não para de se mexer de tanta alegria!")
MSG(69, "{MON} abriu um sorrisão pra você!")
MSG(115, "{MON} ficou tão feliz que começou a dançar!")
MSG(116, "{MON} ficou tão feliz que começou a rolar no chão.")
MSG(117, "{MON} parece muito feliz em ver você.")
MSG(118, "{MON} rola no chão de tanta felicidade!")
MSG(119, "{MON} dá pulos de tanta felicidade!")
MSG(171, "{MON} deu um salto de alegria!")
MSG(176, "{MON} olhou pra você e abriu um sorriso.")
MSG(204, "{MON} parece estar muito feliz!")
MSG(247, "Que felicidade a de {MON}!")
MSG(264, "{MON} parece não caber em si de felicidade!")
MSG(270, "Por algum motivo, {MON} parece muito feliz!")
MSG(272, "{MON} está olhando pra você e sorrindo.")
MSG(385, "{MON} acompanha você com alegria!")
MSG(396, "{MON} está muito feliz!")
MSG(397, "{MON} estava dando pulinhos!")
MSG(405, "{MON} dança por aí com a maior animação!")
MSG(457, "{MON} não sai de perto de você.")
MSG(486, "{MON} está dançando de alegria!")
MSG(500, "{MON} olhou pra você com um brilho nos olhos!")
MSG(519, "{MON} está muito feliz!")
MSG(533, "{MON} parece muito feliz!")
MSG(543, "{MON} parece muito feliz!")
MSG(544, "{MON} parece tão feliz que está até dançando.")
MSG(552, "{MON} olha pra você com alegria e sorri!")
MSG(561, "{MON} ficou tão feliz que saiu dançando!")
MSG(629, "Seu POKéMON parece estar se divertindo muito!")
MSG(631, "A felicidade do seu POKéMON não tem tamanho!")
MSG(637, "Que bom! Seu POKéMON está pulando de alegria!")
MSG(641, "Seu POKéMON parece tão feliz!")
MSG(669, "Seu POKéMON começou a girar de alegria!")
MSG(671, "Seu POKéMON está saltitando de alegria!")
MSG(675, "Seu POKéMON dá pulos e mais pulos de alegria!")
MSG(687, "Seu POKéMON gira e gira de tanta felicidade!")
MSG(706, "{MON} está pulando por aí com alegria!")
MSG(720, "{MON} está olhando pra você e sorrindo!")

/* sMsgNeutral: nada de especial. */
MSG(5, "Olhou pra você e fez que sim com a cabeça.")
MSG(7, "{MON} está rosnando de um jeito que quase parece uma conversa…")
MSG(12, "{MON} não desgruda dos seus pés.")
MSG(23, "{MON} deu um pulinho!")
MSG(43, "De repente, {MON} começou a chegar mais perto!")
MSG(51, "{MON} faz de tudo pra acompanhar você!")
MSG(56, "{MON} se esforçou ainda mais!")
MSG(57, "{MON} deu uma volta completa!")
MSG(58, "{MON} presta toda a atenção em você.")
MSG(60, "{MON} está mostrando sua agilidade!")
MSG(65, "{MON} está olhando bem na sua direção!")
MSG(68, "{MON} está olhando bem nos olhos de {PLAYER}.")
MSG(86, "{MON} olha pra sua cabeça com o olhar perdido.")
MSG(87, "{MON} examina tudo em volta com cuidado!")
MSG(88, "{MON} está de olho em tudo ao redor!")
MSG(100, "De repente, {MON} se virou!")
MSG(105, "{MON} está sentindo os cheiros que vêm no ar.")
MSG(109, "{MON} esbanja bom humor!")
MSG(145, "{MON} se mexeu e mostrou do que é capaz!")
MSG(146, "{MON} parece ter muito interesse em alguma coisa!")
MSG(147, "{MON} olha em volta sem parar.")
MSG(150, "{MON} está dando umas voltas.")
MSG(153, "{MON} dá umas voltas e observa os arredores.")
MSG(166, "{MON} rolou dando voltas e mais voltas!")
MSG(168, "{MON} está montando guarda!")
MSG(170, "{MON} cumprimentou você com entusiasmo!")
MSG(175, "{MON} se virou e está olhando fixo pra você.")
MSG(177, "{MON} olhou pra você e fez que sim com a cabeça.")
MSG(179, "{MON} está rolando pelo chão.")
MSG(202, "{MON} anda com muita cautela!")
MSG(206, "{MON} se empolgou um pouco!")
MSG(209, "{MON} corre de um lado pro outro pra mostrar sua velocidade!")
MSG(225, "{MON} manteve um bom ritmo pra mostrar seu fôlego!")
MSG(273, "{MON} está relaxando.")
MSG(287, "{MON} está pulando por aí!")
MSG(306, "{MON} continua com toda a disposição!")
MSG(322, "{MON} está em silêncio, com uma cara tranquila…")
MSG(343, "{MON} se virou devagar pra ver seu rosto.")
MSG(344, "{MON} relaxa com todo o conforto.")
MSG(349, "{MON} mostra muita calma e confiança.")
MSG(353, "{MON} está observando o rosto de {PLAYER}.")
MSG(354, "{MON} está dizendo oi!")
MSG(356, "{MON} está de vigia!")
MSG(365, "{MON} olha com atenção pro rosto de {PLAYER}.")
MSG(394, "{MON} olha fixo pra bem longe.")
MSG(400, "{MON} olha com toda a paciência pra absolutamente nada.")
MSG(420, "{MON} mantém a calma!")
MSG(458, "{MON} começou a girar sem parar.")
MSG(470, "{MON} se diverte rolando por aí!")
MSG(484, "{MON} está com todo o gás!")
MSG(487, "Seu POKéMON se espreguiçou e está relaxando.")
MSG(530, "Seu POKéMON se espreguiçou e relaxou!")
MSG(534, "{MON} olha com atenção pro horizonte.")
MSG(541, "Seu POKéMON está olhando fixo pro nada…")
MSG(577, "{MON} olha com atenção pro céu.")
MSG(624, "…Seu POKéMON parece meio entediado.")
MSG(642, "Seu POKéMON está no mundo da lua…")
MSG(655, "…Seu POKéMON parece estar pensando em alguma coisa.")
MSG(705, "{MON} nem se mexe nem olha pra nada, como se meditasse.")
MSG(718, "{MON} não tira os olhos do rosto de {PLAYER}.")
MSG(719, "{MON} está cheirando {PLAYER}.")
MSG(728, "{MON} está bem à vontade.")
MSG(755, "{MON} fez que sim bem devagar.")
MSG(757, "{MON} está se concentrando…")

/* sMsgSad: ainda não confia em você. */
MSG(15, "{MON} parece um pouco pra baixo…")
MSG(66, "{MON} desviou o olhar…")
MSG(203, "{MON} está num silêncio nervoso…")
MSG(205, "{MON} parece sentir um certo nervosismo.")
MSG(208, "{MON} parece precisar de um descanso.")
MSG(232, "{MON} está de cara fechada…")
MSG(233, "{MON} sente um pouco de nervosismo…")
MSG(234, "{MON} está com um pouco de medo.")
MSG(236, "{MON} parece hesitar um pouco…")
MSG(265, "Por algum motivo, {MON} parece estar com raiva!")
MSG(266, "Alguma coisa está deixando {MON} com os nervos à flor da pele!")
MSG(269, "{MON} parece sentir um pouco de vergonha.")
MSG(523, "{MON} parece infeliz com alguma coisa…")
MSG(542, "Seu POKéMON parece infeliz com alguma coisa.")
MSG(557, "{MON} está com cara de raiva!")
MSG(576, "Seu POKéMON virou pro outro lado com um ar de desafio…")
MSG(625, "Seu POKéMON parece um pouco triste!")
MSG(633, "Seu POKéMON parece pensativo e meio pra baixo…")
MSG(649, "Seu POKéMON parece um tanto desanimado…")
MSG(653, "Seu POKéMON parece um tanto desanimado…")
MSG(670, "…Seu POKéMON parece se sentir meio sozinho.")
MSG(703, "{MON} parece triste por algum motivo…")

/* sMsgTired: com poucos PS. */
MSG(95, "{MON} parece que vai cair a qualquer momento!")
MSG(165, "{MON} se esforça muito pra acompanhar você…")
MSG(345, "{MON} mal para em pé e parece que vai cair.")
MSG(359, "{MON} parece que está quase caindo!")
MSG(401, "{MON} continua andando, mas só na força de vontade.")
MSG(634, "…Parece que seu POKéMON está exagerando um pouco.")

/* sMsgPoison: com veneno. */
MSG(395, "{MON} está tremendo por causa do veneno…")
MSG(626, "Ah! Parece que seu POKéMON comeu alguma coisa que fez mal…")

/* sMsgBurn: com queimadura. */
MSG(328, "A queimadura de {MON} parece doer muito!")

/* sMsgParalysis: com paralisia. */
MSG(47, "{MON} parece ter dificuldade pra se mexer!")
MSG(235, "{MON} parece ter levado um choquinho!")
MSG(622, "Seu POKéMON parece ter levado um pequeno choque!")
MSG(662, "Ai! Seu POKéMON parece ter levado um choque de leve.")

/* sMsgSleep: com sono (488 também no CENTRO POKéMON). */
MSG(402, "{MON} luta como pode contra o sono…")
MSG(403, "{MON} está cabeceando, quase pegando no sono…")
MSG(404, "{MON} está com uma cara de sono…")
MSG(488, "Seu POKéMON está relaxado e com soninho.")

/* sMsgFreeze: com congelamento. */
MSG(628, "…Seu POKéMON parece travado e não consegue se mexer.")

/* sMsgHeldItem: leva um item. */
MSG(9, "{MON} quase se esqueceu do item que estava segurando: {ITEM}!")
MSG(323, "{MON} segurou com força o item que leva: {ITEM}!")
MSG(324, "{MON} está olhando pro item que segura: {ITEM}.")
MSG(325, "{MON} não tira os olhos do item que segura: {ITEM}.")
MSG(485, "{MON} balança seu item, {ITEM}, e cantarola com alegria.")

/* sMsgRain: chuva. */
MSG(94, "{MON} levou um susto com a chuva!")
MSG(194, "{MON} parece detestar ficar na chuva…")
MSG(515, "{MON} parece não gostar nada de se molhar…")
MSG(594, "{MON} não parece nada feliz com esse banho de chuva…")

/* sMsgRainWater: chuva, tipo ÁGUA. */
MSG(92, "{MON} parece gostar da chuva!")
MSG(93, "{MON} está adorando a chuva!")
MSG(514, "Seu POKéMON parece feliz de estar todo molhado!")
MSG(593, "{MON} parece feliz com esse banho de chuva!")
MSG(595, "{MON} parece adorar o frescor da chuva!")

/* sMsgRainGrass: chuva, no mato alto. */
MSG(371, "{MON} está se protegendo da chuva no mato.")
MSG(373, "{MON} brinca de espirrar água no mato molhado.")

/* sMsgHot: calor. */
MSG(89, "{MON} parece infeliz com tanto calor…")
MSG(90, "{MON} está de cabeça baixa por causa do calor.")
MSG(245, "{MON} parece sentir muito calor…")
MSG(453, "Seu POKéMON parece incomodado com o calor…")
MSG(549, "Seu POKéMON parece estar com muito calor…")

/* sMsgHotFire: calor, tipo FOGO. */
MSG(91, "{MON} parece estar adorando o calor!")
MSG(452, "Com esse calor, seu POKéMON está cheio de energia!")

/* sMsgFineDay: tempo bom. */
MSG(459, "Seu POKéMON parece feliz com esse tempo lindo!")
MSG(367, "{MON} sente uma brisa leve e gostosa.")
MSG(218, "{MON} olhou pro céu, e a luz ofuscou sua vista!")

/* sMsgSandstorm: tempestade de areia. */
MSG(133, "Uma gota de suor escorre pelo rosto de {MON}…")
MSG(311, "{MON} não sossega e olha pra todo lado.")

/* sMsgSandstormGround: tempestade de areia, tipo TERRESTRE. */
MSG(447, "Seu POKéMON está soprando areia pro alto!")

/* sMsgFog: neblina. */
MSG(309, "{MON} olha pra todo lado, sem saber onde está.")
MSG(312, "{MON} olha em volta com a cabeça nas nuvens.")

/* sMsgAsh: cinza vulcânica. */
MSG(493, "Seu POKéMON sentiu cheiro de fumaça.")

/* sMsgCold: frio. */
MSG(17, "{MON} se encosta em você, tremendo de frio!")
MSG(183, "{MON} parece não gostar do frio…")
MSG(185, "{MON} se encolheu um pouco por causa do frio…")
MSG(248, "{MON} parece estar com muito frio!")
MSG(267, "{MON} parece estar com um pouco de frio…")
MSG(294, "{MON} está tremendo…")
MSG(386, "{MON} está tremendo de frio…")
MSG(424, "……Seu POKéMON parece estar com um pouco de frio.")
MSG(508, "{MON} se aconchegou em você pra se aquecer!")
MSG(509, "{MON} chegou mais perto, parece que está com frio.")

/* sMsgColdIce: frio, tipo GELO. */
MSG(182, "Com esse frio, {MON} está de ótimo humor!")
MSG(184, "{MON} festeja o frio com alegria!")
MSG(507, "{MON} parece adorar o frio!")
MSG(524, "Esfriou um pouco, e {MON} ficou de bom humor!")

/* sMsgIceFloor: chão de gelo. */
MSG(172, "{MON} está tocando no gelo.")
MSG(173, "{MON} está roendo o gelo.")
MSG(389, "{MON} escorregou e parece que vai cair!")
MSG(390, "{MON} parece adorar deslizar pra lá e pra cá!")
MSG(456, "Seu POKéMON escorregou e quase caiu!")
MSG(502, "Seu POKéMON parece surpreso ao tocar no gelo!")
MSG(528, "Seu POKéMON parece se divertir deslizando!")

/* sMsgSea: perto da água. */
MSG(113, "{MON} está olhando pro mar.")
MSG(114, "{MON} se empolga ao ver o mar!")
MSG(167, "{MON} fareja o ar e sente o cheiro da maré.")
MSG(186, "A brisa do mar parece fazer bem a {MON}!")
MSG(255, "{MON} observa com atenção o vaivém do mar.")
MSG(261, "{MON} escuta com atenção o som das ondas.")
MSG(262, "{MON} olha as ondas com alegria!")
MSG(476, "Seu POKéMON não tira os olhos do mar!")
MSG(556, "Seu POKéMON parece louco pra ir pro mar!")
MSG(739, "{MON} está com o olhar fixo no mar.")

/* sMsgSand: areia. */
MSG(250, "{MON} está brincando na areia!")
MSG(448, "Seu POKéMON olha com alegria as pegadas de {PLAYER}!")
MSG(449, "Seu POKéMON olha com alegria as pegadas de {PLAYER}!")

/* sMsgPuddle: poça. */
MSG(315, "{MON} está brincando na poça!")
MSG(415, "{MON} está espirrando água na poça!")
MSG(416, "{MON} está olhando os reflexos na água.")

/* sMsgGrass: mato alto. */
MSG(157, "{MON} brinca de arrancar pedacinhos de mato.")
MSG(158, "{MON} está mastigando mato.")
MSG(159, "{MON} brinca de arrancar mato!")
MSG(251, "{MON} se diverte se enroscando no mato alto!")
MSG(252, "{MON} se enroscou no mato alto!")
MSG(253, "{MON} vive tropeçando no mato alto!")
MSG(254, "{MON} está mordendo o mato alto!")
MSG(369, "{MON} está cheirando o mato.")
MSG(372, "{MON} está rolando no mato.")
MSG(374, "{MON} parece ter ficado sem saída no meio do mato!")
MSG(376, "{MON} percebeu o cheiro do mato.")
MSG(377, "{MON} está olhando fixo pro mato.")
MSG(378, "{MON} está pisoteando o mato!")
MSG(379, "{MON} está arrancando o mato!")

/* sMsgForest: BOSQUE PETALBURG. */
MSG(130, "{MON} brinca no meio das folhas caídas.")
MSG(151, "{MON} passeia por aí, curtindo a paisagem do bosque.")
MSG(154, "{MON} parece ter muito interesse na árvore.")
MSG(178, "{MON} está olhando a luz do sol entre as árvores.")
MSG(279, "{MON} está brincando com uma folha!")
MSG(280, "O som das folhas ao vento parece relaxar {MON}…")
MSG(281, "{MON} parece escutar o som das folhas ao vento.")
MSG(282, "{MON} brinca de tocar nas folhas.")
MSG(327, "{MON} não para de olhar pra todo lado no bosque.")

/* sMsgCave: caverna. */
MSG(127, "{MON} está olhando pras profundezas…")
MSG(128, "{MON} olha pras profundezas e treme…")
MSG(212, "{MON} sente um certo nervosismo neste espaço apertado!")
MSG(213, "{MON} anda com cautela neste lugar fechado!")
MSG(241, "{MON} olhou pro teto e levou um susto!")
MSG(242, "{MON} olhava pro teto e quase caiu!")
MSG(243, "{MON} está olhando pro teto.")
MSG(263, "{MON} parece ouvir um som estranho.")
MSG(314, "{MON} levou um susto com a água que pinga!")
MSG(547, "Seu POKéMON parece ouvir alguma coisa na parede…")
MSG(550, "{MON} parece sentir um pouco de claustrofobia.")
MSG(742, "{MON} está olhando pra cima, pro teto.")
MSG(750, "{MON} sente nervosismo e uma pontinha de claustrofobia.")

/* sMsgEerie, sMsgGhost: MONTE PYRE, NAVIO ABANDONADO, PILAR CELESTE; tipo
 * FANTASMA. */
MSG(226, "{MON} sente uma presença fora do comum…")
MSG(256, "{MON} parece ter medo de alguma coisa…")
MSG(258, "{MON} sentiu uma coisa estranha e levou um susto!")
MSG(259, "{MON} está percebendo alguma coisa…")
MSG(398, "{MON} sente alguma coisa…")
MSG(399, "{MON} sente alguma coisa e está uivando!")
MSG(592, "Seu POKéMON está desconfiado e olha pra todo lado.")

/* sMsgIndoors: dentro de casa. */
MSG(214, "{MON} quer saber como estão as coisas lá fora!")
MSG(216, "{MON} mal pode esperar pra ver a rua!")
MSG(217, "{MON} cutuca você porque quer ir lá pra fora!")
MSG(228, "{MON} está escutando os sons do prédio.")
MSG(338, "{MON} rolou pelo chão!")
MSG(341, "{MON} está cheirando o chão.")
MSG(342, "{MON} está cheirando o chão.")
MSG(384, "{MON} está farejando a sala toda.")

/* sMsgMart: POKé MART. */
MSG(240, "{MON} não tira os olhos dos produtos à venda!")
MSG(466, "Seu POKéMON está olhando vários itens.")
MSG(491, "Seu POKéMON olha as prateleiras sem parar.")
MSG(510, "{MON} olha as prateleiras com atenção.")

/* sMsgPokemonCenter: CENTRO POKéMON. */
MSG(319, "{MON} cumprimentou todo mundo!")
MSG(417, "{MON} está dizendo oi pra todo mundo!")

/* sMsgMountain: montanha. */
MSG(219, "{MON} está olhando pro alto da montanha…")
MSG(220, "{MON} olhou pra montanha alta e soltou um grito!")
MSG(331, "{MON} olha com atenção pra montanha.")
MSG(333, "{MON} olha pra montanha como quem mal pode esperar pra subir.")
MSG(605, "Seu POKéMON olha com atenção pro pico da montanha.")
MSG(621, "Ué? Seu POKéMON achou alguma coisa no alto da montanha?")

/* sMsgWaterfall: CATARATA DOS METEOROS. */
MSG(221, "{MON} parece cismar com a cachoeira!")
MSG(222, "{MON} está escutando o som da cachoeira.")
MSG(223, "{MON} parece ouvir alguma coisa dentro da cachoeira…")
MSG(224, "Será que {MON} achou alguma coisa dentro da cachoeira…?")

/* sMsgMachine: lugares com máquinas. */
MSG(140, "{MON} está escutando o som da máquina.")
MSG(141, "{MON} parece querer tocar na máquina!")
MSG(142, "{MON} olha a máquina com atenção.")
MSG(289, "{MON} olha a máquina de um jeito estranho.")
MSG(413, "{MON} está tentando tocar na máquina.")
MSG(730, "Seu POKéMON parece preocupado com a máquina ligada.")

/* sMsgBoat: S.S. TIDAL. */
MSG(292, "{MON} balança junto com o navio!")
MSG(305, "{MON} parece gostar do passeio de navio!")
MSG(307, "{MON} ainda não quer descer do navio!")
MSG(347, "{MON} dança no balanço do navio!")
MSG(430, "……Seu POKéMON está olhando o navio balançar.")

/* sMsgMorning: de manhã. */
MSG(81, "{MON} está contemplando o sol da manhã…")
MSG(446, "Seu POKéMON contempla com alegria o sol da manhã!")

/* sMsgEvening: ao entardecer. */
MSG(337, "{MON} está contemplando o céu vermelho…")
MSG(429, "……Seu POKéMON está olhando o céu vermelho.")
MSG(606, "Seu POKéMON olha com alegria o céu vermelho!")

/* sMsgNight: à noite. */
MSG(348, "{MON} está contemplando o céu da noite…")
MSG(584, "Seu POKéMON contempla com alegria o lindo céu estrelado!")
MSG(607, "Seu POKéMON olha encantado pro céu da noite!")

/* sMsgFire: tipo FOGO. */
MSG(96, "{MON} solta fogo com toda a força!")
MSG(189, "{MON} atiçou o fogo da cauda!")
MSG(302, "{MON} cuspiu fogo!")
MSG(303, "{MON} soltou fogo e deu um grito!")
MSG(358, "{MON} cospe fogo com toda a energia!")
MSG(410, "{MON} soprou uma bola de fogo.")
MSG(411, "{MON} soprou umas bolas de fogo.")
MSG(412, "{MON} está cuspindo fogo!")
MSG(612, "{MON} soprou uma labareda com a maior empolgação!")

/* sMsgElectric: tipo ELÉTRICO. */
MSG(135, "{MON} parece sentir uma energia eletrizante!")
MSG(716, "{MON} solta faíscas e pula em círculos com alegria!")

/* sMsgGrassType: tipo PLANTA. */
MSG(238, "{MON} estalou seu cipó!")
MSG(239, "{MON} balançou seu cipó!")
MSG(299, "{MON} soltou no ar um anel de esporos!")
MSG(406, "{MON} está mexendo sua folha.")
MSG(407, "{MON} está balançando sua folha.")
MSG(408, "{MON} está jogando uma folha pra lá e pra cá!")
MSG(722, "{MON} soltou no ar um anel de esporos!")

/* sMsgWater: tipo ÁGUA. */
MSG(120, "{MON} espirra água por aí com alegria!")
MSG(284, "{MON} dança e espirra água pra todo lado!")
MSG(317, "{MON} cuspiu um jato d'água!")
MSG(565, "Seu POKéMON se diverte espirrando água!")
MSG(596, "Seu POKéMON brinca e espirra água pra todo lado!")
MSG(619, "Uaah! De repente, seu POKéMON espirrou água!")

/* sMsgGround: tipo TERRESTRE. */
MSG(174, "{MON} arranha o chão como se procurasse alguma coisa.")
MSG(199, "{MON} brinca de cavar o chão.")
MSG(467, "{MON} está cavando o chão com alegria!")
MSG(531, "{MON} faz barulho enquanto cava o chão com alegria!")
MSG(553, "{MON} está se enterrando no chão com alegria!")

/* sMsgRock: tipo PEDRA. */
MSG(468, "{MON} começou a triturar as pedras!")
MSG(469, "{MON} se diverte batendo uma pedra na outra!")
MSG(753, "{MON} está rolando uma pedra por aí.")

/* sMsgDragon: tipo DRAGÃO. */
MSG(711, "{MON} mostrou as garras e soltou um RUUUUGIDO!")
MSG(712, "{MON} moveu seu longo corpo e soltou um rugido enorme!")
MSG(714, "O corpo de {MON} tremeu com um grande rugido!")

/* sMsgFighting: tipo LUTADOR. */
MSG(201, "{MON} parece estar se aquecendo…")
MSG(231, "{MON} se esforça pra mostrar seu grande poder!")
MSG(690, "{MON} aproveitou pra mostrar sua força!")

/* sMsgFlying: tipo VOADOR. */
MSG(336, "{MON} voa pelo céu com elegância!")
