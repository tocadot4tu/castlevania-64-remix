# Área de mods do CV64 Recomp

Mods carregados pelo `CV64_Recomp.exe` original, sem recompilar o jogo.

## Como funciona

- `zlib.dll` na pasta do jogo é o **carregador de mods**. Ele repassa todas as funções para o zlib real (`zlib_orig.dll`).
- Ao abrir o jogo, ele lê `mods/<nome>/mod.ini`. Todo mod com `Enabled=1` e `Dll=...` é carregado.
- Os mods recebem uma API (`host/cv64_mod_api.h`) com:
  - acesso à RAM do N64;
  - um callback a cada leitura do controle, onde dá para ler e alterar botões e analógico.
- Log: `mods/modhost.log`.

Os endereços internos do exe vêm do PDB oficial (`source/x64/Release/CV64_Recomp.pdb`). O PDB corresponde exatamente ao build com timestamp `6991EA52`. Em outro build do exe, os mods não se ativam.
Para procurar outros símbolos:

```
python -I tools/pdbsyms.py ../CV64_Recomp.exe ../source/x64/Release/CV64_Recomp.pdb "^nome$"
```

## Mods

### free_camera

Câmera sempre livre e movimentação relativa à câmera. Os ajustes ficam em `mods/free_camera/mod.ini`.

| Controle | Ação |
|---|---|
| Analógico direito | gira a câmera |
| Mouse | gira a câmera (capture com **F4**) |
| Roda do mouse | zoom |
| Setas / D-pad esq./dir. | giram a câmera |
| R | volta o controle ao jogo enquanto segurado (centraliza) |

Em menus, cutscenes, primeira pessoa e R-lock, o jogo volta a controlar a câmera.

O mod coloca a câmera interna do jogo na posição da câmera livre, então o jogo já calcula o movimento a partir da sua visão.
Se a câmera girar ao contrário do esperado, use `invert_x=1` ou `invert_y=1`.

### Mira over the shoulder (dentro do free_camera)

- **Segure o botão direito do mouse**: a câmera vai para o ombro e aparece um retículo no centro da tela. O clique direito também captura o mouse (o exe original soltava o mouse no clique direito; o mod intercepta isso).
- **Ande mirando**: o personagem anda de lado (strafe) a 60% da velocidade, sempre virado para a mira (`move_speed`, `freeze_movement`).
- **Clique esquerdo (B)** enquanto mira: o personagem para por `whip_lock_ms`, vira para o ponto do retículo e chicoteia.
- A direção do chicote é calculada pelo alcance real medido no jogo: a área de acerto do chicote é uma esfera de raio 45 cuja posição chega a ~43 unidades à frente (`whip_reach`). O mod vira o personagem para o ponto onde o raio do retículo cruza esse alcance, então o centro do golpe cai sobre o retículo.
- O carregador de mods chama os mods a cada quadro (`AddFrameCallback`, API v2), o que desenha o retículo.
- **Busto inclinado pela mira**: mirando para cima o peito do Reinhardt inclina para trás, mirando para baixo inclina para frente, e o chicote é lançado nessa inclinação. O stub da câmera soma o ângulo ao osso do peito (eixo 2) depois que a animação o define, a cada quadro (`torso_*` no `mod.ini`).
- **Chicote para cima/baixo (`whip_follows_pitch=1`, `whip_tilt=1`):** mirando para cima ou para baixo, o chicote desenhado sai inclinado na direção do retículo e a área de acerto vai junto com a ponta (mirando 35° para cima, a ponta fica ~33 unidades acima do chão a 37 à frente; 35° para baixo, ~−7). O chicote é uma figura própria (objeto de trabalho no slot do conjunto de modelos logo antes da raiz `0x2040`). No início do golpe o jogo grava a direção do golpe em `+0x54` desse objeto, sempre com Y = 0, e monta a matriz da raiz a partir desse vetor (`0x80003A40`). O mod dá a esse vetor a inclinação do retículo; só dado, nenhuma instrução do jogo é alterada.
- Com `whip_tilt=0` o desenho fica reto e só a área de acerto sobe/desce (feito no gancho da câmera, que roda depois do código do golpe e antes do teste de acerto). Saltos diretos (`J`/`JAL`) de código do mod para o código do jogo travam o recompilador do emulador; por isso nada disso desvia funções do jogo.
- **Alcance do chicote (`whip_length=1.5`):** a matriz da raiz do chicote é escalada pelo `size.x` dela, ao longo do chicote; o mod multiplica esse valor. O acerto acompanha a ponta, então o alcance sobe junto (43 → 64 com 1,5).
- **Sem pulo na mira; esquiva (`dodge=1`):** segurando a mira, o A não pula. A + direcional para o lado ou para trás faz um passo rápido rente ao chão, relativo à câmera. O passo é movido pelo próprio jogo (corrida acelerada `dodge_speed` vezes por `dodge_ms`), então para em paredes e barrancos como o andar normal; a pose da mira é mantida e o embalo é zerado no fim. Não usa R, então não aparece "Normal View". `dodge_ground=0` usa o saltinho original do jogo.
- **Trava de alvo na mira (`lock_wheel=1`):** enquanto você mira, a trava automática do jogo fica desligada (os testes de "alvo marcado" em `0x803DBBD0` e `0x803D93F0` viram "sem alvo"), então o chicote vai para onde o retículo aponta. A **roda do mouse** trava no inimigo mais perto do retículo e, girando de novo, troca para o próximo (para cima = direita, para baixo = esquerda). A mira passa a seguir o inimigo, o retículo fica vermelho e o marcador do próprio jogo vai para o mesmo inimigo; na mira livre (sem trava) o marcador do jogo não aparece (um stub em `0x80600800`, chamado no laço de alvos do jogo em `0x8002594C`, esconde os outros candidatos enquanto a trava está ativa). Cada clique da roda troca uma vez, com no mínimo 0,25 s entre trocas. **Clique do meio** ou soltar a mira desliga a trava. Os inimigos vêm da própria lista de alvos do jogo (`0x800D7FC0`).
- **Esquiva (`dodge_ground=0`, padrão):** mirando, pulo + lado ou trás faz o saltinho de esquiva do próprio jogo, com colisão e animação dele, sem frear antes. O jogo transforma o pulo em saltinho quando o personagem está quase parado e o direcional aponta para o lado ou para trás (início do pulo em `0x8002B504`); o mod zera a velocidade só no quadro do pulo, então o saltinho sai na hora mesmo correndo ou travado num inimigo. Logo depois de uma chicotada, ele sai assim que o golpe termina. `dodge_force=0` volta ao método antigo (parar na postura do R e depois pular).
- **Sem meia-volta na mira (`no_turn=1`, padrão):** enquanto o botão direito está segurado, o corpo fica sempre virado para o retículo, andando para trás ou para os lados. O mod mexe em dois pontos do código do Reinhardt e desfaz os dois ao soltar a mira:
  1. Os limites da decisão de meia-volta (`0x803DD740/744`, cerca de ±110°) ficam fora de alcance.
  2. As três gravações que giram o corpo 25% por quadro em direção ao movimento (`0x803D66D0`, `0x803D68E8`, `0x803D6C68`) viram NOP.
  Em outro personagem o código é diferente e nada é alterado.
- **Andar para trás na mira (`reverse_walk=1`):** em vez da meia-volta do jogo, o mod toca a animação de **caminhada lenta** (a que o jogo usa com o analógico pouco inclinado) ao contrário, na velocidade normal da mira e com o corpo virado para o retículo. A animação é reconhecida sozinha no começo de qualquer movimento. Ajustes: `back_anim_speed` (ritmo dos passos), `back_reverse=0` (toca para frente em vez de inverter), `back_speed` (limite de velocidade para trás).

### Câmera presa ao personagem
- `follow_player=1` (seção `[Camera]`): a câmera orbita o personagem a `distance` (65) e `height` (10), em vez do ponto de mira da câmera original. Medido: o ponto do jogo atrasa até ~17 unidades quando ele corre e muda de enquadramento em combate, o que fazia a câmera "se perder". A altura é suavizada (`height_smooth`) para pulos e escadas.

### skip_cutscenes

O jogo original já pula a maioria das cutscenes com **START** (Enter). Este mod usa o mesmo mecanismo do jogo (`Cutscene.skip_cutscene`), então a cena termina pelo caminho normal. Ele adiciona:

- outros botões para pular (`skip_buttons`, padrão **B**);
- pulo automático de todas as cutscenes (`auto_skip=1`).

A abertura e a cena do título (cutscenes 1 e 2) não podem ser puladas. O número de cada cutscene vai para o `modhost.log`.
Os endereços vêm da decompilação do CV64 (`decomp/`, github.com/k64ret/cv64).

## Compilar e instalar

```
build.bat       (Visual Studio 2026 Build Tools)
install.bat     (copia para a pasta do jogo; salva o zlib original como zlib_orig.dll)
uninstall.bat   (restaura o zlib original)
```

## Overclock (mods/overclock)

Lentidões com a tela em 60 fps vinham do N64 emulado: nas cenas pesadas a lógica do jogo
não terminava o quadro a tempo (quadros de 48–69 ms, 6 a 13 a cada 5 s). O exe usa
CountPerOp=2 (ritmo original do N64). O mod acha `cp0.count_per_op` dentro de `g_dev`,
troca para 1 (2x mais instruções por quadro) e descarta o código recompilado.
Medido: 0 quadros lentos da lógica em 30 s de gameplay. Ajuste em `mods\overclock\mod.ini`.

O carregador grava a cada 5 s uma linha `perf` no `mods\modhost.log` (ritmo da lógica e da
tela, maiores intervalos e o tempo gasto pelos mods). O registro de botões agora só liga
com a variável de ambiente `CV64_BTNLOG=1`.

## Colisão da câmera e personagem transparente ([Collision] no free_camera)

O stub da câmera chama, a cada quadro desenhado, o teste de segmento do próprio jogo
`0x8001E0BC(início, vetor, saída, tipos)` (tipos 0 chão, 1 parede, 2 teto, 3 especial;
lista `0x03020100`), do ombro até um pouco além da câmera. A saída fica em `0x806005F0`
(+4 triângulo, +0xC ponto). Se bater, a câmera vai para a frente da parede na hora e volta
devagar quando o caminho libera.

Transparência: as listas de desenho do Reinhardt (arquivo de assets do `Model+0x3C`, base
na tabela `0x80387DB8`) fixam modo opaco (`E200001C C8113078`) e alfa do combinador. Com a
câmera perto, o mod troca esse modo para `ZB_XLU_SURF2` e o alfa do 2º ciclo para
`COMBINED × ENV`, liga a flag `0x0400` (cor de ambiente) nos ossos e coloca o alfa nela.
Ao afastar, tudo volta ao original. Só começa quando a colisão traz a câmera mais perto do
que a posição normal dela, então a câmera de mira continua sólida.

O jogo roda a lógica a 30 quadros por segundo (gameState_settings: DELAY_30FPS). Forçar 60
dobra a velocidade de tudo; não use.

## Armas secundárias na mira (free_camera)

Com o botão direito segurado, a arma secundária (C-baixo) vai para o retículo:
faca (reta, o mod desfaz a queda a cada quadro) e cruz vão retas; o machado faz um arco
de granada que cai no ponto do chão sob o retículo; a água benta cai nesse mesmo ponto
(o mod troca o ponto de pouso que o código do Reinhardt calcula, 0x803DBD50..74, só
enquanto mira). Com inimigo travado pela roda, todas vão no inimigo.
