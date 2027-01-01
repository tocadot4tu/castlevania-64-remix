# Castlevania 64 REMIX

Melhorias para jogar o Castlevania de Nintendo 64 no PC como um jogo atual: câmera livre, mira moderna, especiais, minimapa, widescreen de verdade, 60 quadros por segundo e tudo em português. Prefere como era em 1999? O **ORIGINAL MODE** desliga as melhorias com um clique.

Projeto de fã, gratuito, feito por **Toca do Tatu** ([@Toca_Tatu](https://www.youtube.com/@Toca_Tatu)) em cima do [CV64 Recomp](https://github.com/spacefarergames/CV64-Recomp), da **Spacefarer Retro Remasters**.

> **A ROM não está aqui e não será fornecida.** Você precisa da sua, tirada do seu próprio cartucho: **Castlevania (USA), versão 1.0**. [Veja os detalhes](#qual-rom-usar).

**Nesta página:** [Qual ROM usar](#qual-rom-usar) · [Instalação](#instalação) · [Meu antivírus acusou](#meu-antivírus-acusou-o-instalador) · [Problemas comuns](#problemas-comuns) · [Novidades da 1.1](#novidades-da-versão-11) · [Melhorias](#melhorias) · [ORIGINAL MODE](#original-mode) · [Controles](#controles) · [Compilar](#compilar) · [Créditos](#créditos-e-licença)

## Qual ROM usar

**Castlevania (USA), de Nintendo 64, versão 1.0 (Rev 0)**, sem modificações. É a única aceita.

| | |
|---|---|
| Jogo | Castlevania (Nintendo 64, 1999) |
| Região | Estados Unidos (NTSC) |
| Versão | 1.0 (Rev 0) |
| Código interno | `ND3E` |
| Tamanho | 12.582.912 bytes (12 MB) |
| Formatos | `.z64`, `.n64` ou `.v64` |
| CRC32 (`.z64`) | `8B0D3C00` |
| MD5 (`.z64`) | `1cc5cf3b4d29d8c3ade957648b529dc1` |
| SHA-1 (`.z64`) | `989a28782ed6b0bc489a1bbbd7bec355d8f2707e` |

**Não funcionam:** a versão europeia, a japonesa, outras revisões da americana, ROMs traduzidas ou modificadas, nem o *Castlevania: Legacy of Darkness*, que é outro jogo. A tradução para português já vem no REMIX.

Não precisa conferir esses números à mão: o instalador verifica a ROM e avisa se não for a certa. Em `.n64` e `.v64` eles são diferentes, mas o instalador converte sozinho.

## Instalação

### O que você precisa

- Windows 10 ou 11, de 64 bits
- Placa de vídeo com OpenGL (NVIDIA, AMD ou Intel), com o driver atualizado
- A sua ROM: [**Castlevania (USA), versão 1.0**](#qual-rom-usar), sem modificações

Não precisa instalar mais nada: emulador e bibliotecas já vêm no pacote.

### Passo a passo

1. **Baixe o instalador.** Em **Releases**, à direita desta página, baixe o `Castlevania64_REMIX_v1.1.zip` (cerca de 580 MB, com as texturas HD) e **extraia o arquivo inteiro** para uma pasta. Depois abra o `Instalar.exe`, que precisa ficar ao lado do `Dados.zip`.
2. **Abra o arquivo.** Ele não tem assinatura digital, então o Windows pode mostrar uma tela azul de aviso. Clique em **Mais informações** e depois em **Executar assim mesmo**.
3. **Escolha a sua ROM.** Clique em **Procurar** no campo da ROM. Se ela estiver em um `.zip`, extraia antes. O instalador confere o arquivo e avisa se for outra versão, outro jogo ou uma ROM alterada.
4. **Escolha a pasta.** Qualquer uma, menos `Arquivos de Programas` e `Windows`, porque o jogo grava configurações na própria pasta. Ela precisa de 750 MB livres.
5. **Texturas HD.** Já vêm no instalador e são copiadas junto. São as do CV64 Recomp 1.1 da Spacefarer; dá para desligar no launcher.
6. **Clique em Instalar** (marque o atalho na área de trabalho, se quiser) e espere aparecer **Pronto!**
7. **Jogue** pelo atalho ou pelo `Castlevania64_Launcher.exe`, na pasta do jogo. No launcher você ajusta vídeo, câmera, controles e o resto antes de clicar em **Jogar**.

### Atualizar

Baixe o instalador novo e instale na **mesma pasta**. Suas configurações e seu progresso são mantidos.

### Remover

Abra o `Desinstalar.exe`, na pasta do jogo. Ele tira só o que foi instalado. O progresso salvo não é apagado: fica em `%APPDATA%\Mupen64Plus\save`.

### Meu antivírus acusou o instalador

É provável que aconteça, e preferimos avisar antes. Em 01/01/2027 enviamos o `Instalar.exe` da versão 1.1 ao VirusTotal: **12 de 70 antivírus acusaram**, entre eles o da Microsoft (o Defender, que já vem no Windows), Kaspersky, Malwarebytes e Symantec. Avast, Avira e BitDefender, por exemplo, não acusaram. [Veja o resultado completo](https://www.virustotal.com/gui/file/7e03976af8916baa0d27ed51489040ccb387f00ed819baaa971678ccea70bdc7).

Os alertas são quase todos genéricos ou de inteligência artificial, como `Trojan:Win32/Wacatac.B!ml` e `HEUR:Trojan.Win32.Generic`: apontam suspeita pelo jeito do programa. Revisamos o código do instalador e não achamos nada malicioso. Acreditamos que seja alarme falso, mas a decisão de instalar é sua. Os motivos mais prováveis:

- **Não tem assinatura digital.** O certificado é pago, e este é um projeto gratuito de fã.
- **Ele monta um programa no seu PC.** O jogo vem sem a ROM, e o instalador coloca a sua dentro do executável. Programas que alteram outros programas costumam levantar suspeita.
- **É novo e pouco baixado**, então o antivírus ainda não o conhece.

O que fizemos a respeito:

- O instalador é pequeno e os dados ficam à vista, no `Dados.zip` ao lado dele. Dá para abrir e ver tudo o que será instalado.
- O instalador não acessa a internet sozinho, não mexe no registro e não se coloca para iniciar com o Windows.
- O código do instalador está aqui, em [`modding/instalador/instalador.cs`](modding/instalador/instalador.cs).

Se ficar na dúvida:

1. Baixe só pela página de **Releases** deste projeto. Para conferir se o arquivo é o nosso, o SHA-256 do `Instalar.exe` 1.1 é `7e03976af8916baa0d27ed51489040ccb387f00ed819baaa971678ccea70bdc7`.
2. Envie o `Instalar.exe` ao [VirusTotal](https://www.virustotal.com) e compare com o resultado acima.
3. Peça uma nova análise à [Microsoft](https://www.microsoft.com/wdsi/filesubmission) ou à [Kaspersky](https://opentip.kaspersky.com). Isso ajuda todo mundo.
4. Se preferir, [compile você mesmo](#compilar).

Se não se sentir seguro, não instale.

### Problemas comuns

| O que aconteceu | O que fazer |
|---|---|
| "É Castlevania, mas de outra versão ou com alteração" | A ROM precisa ser a americana 1.0. Compare com a [tabela](#qual-rom-usar) |
| "Este arquivo não é a ROM certa: ela tem 12 MB" | Provavelmente ainda está compactada. Extraia o `.zip` e tente de novo |
| O `Instalar.exe` sumiu depois de extrair | Provavelmente foi o antivírus. Veja [Meu antivírus acusou](#meu-antivírus-acusou-o-instalador) |
| O instalador pede para fechar o jogo | Feche o jogo e o launcher que estão abertos nessa pasta |
| O jogo não abre ou a tela fica preta | Atualize o driver da placa de vídeo |
| O jogo está pesado | No launcher, diminua a resolução interna e a suavização, que são o que mais pesa na placa |

## Novidades da versão 1.1

- **[ORIGINAL MODE](#original-mode):** jogue como no Nintendo 64, com um botão para ligar e desligar.
- **Controle de Nintendo 64:** um assistente no launcher configura um botão de cada vez.
- **Descer das plataformas com segurança**, sem cair.
- **Corrigido:** o personagem ficava invisível depois de passar por uma porta.
- **Corrigido:** segurar a mira enquanto a porta abria prendia o personagem nela.
- **Corrigido:** a porta fechada tampava o personagem na câmera 3D.
- **Placas de câmera** ("Visão Ação" e "Visão Batalha") agora em português.

## Melhorias

### Câmera
- **Câmera 3D livre**, controlada pelo mouse ou pelo analógico direito.
- **As câmeras originais continuam lá** (Normal, Ação e Batalha): troque a qualquer momento com as teclas 1 a 4, útil em trechos de plataforma.
- No estilo 3D livre, o jogo ainda assume a câmera em certas salas e plataformas, para não atrapalhar os pulos.

### Combate
- **Mira precisa, sobre o ombro**, com retículo e troca de lado.
- **Trava no inimigo**, com alvo novo na tela, troca de alvo pela roda do mouse e passagem opcional para o próximo inimigo.
- **Esquiva** durante a mira.
- **Especial do Reinhardt:** uma cruz de fogo que derruba os inimigos comuns de uma vez.
- **Especial da Carrie:** ela levita, junta a energia em volta do corpo e explode em luz.
- **Barra de especial** que enche ao derrotar inimigos. Contra chefes, o dano é alto, mas não resolve a luta sozinho.
- **Carrie renovada:** tiros que buscam o alvo e ataque mais fácil de usar em movimento.
- **Armas secundárias à mão:** as que você encontrar podem ser trocadas com uma tecla. Se preferir, dá para voltar à regra original, uma por vez.

### Movimento
- **Corrida rápida**, com a postura do personagem inclinada para a frente.
- **Andar devagar sem cair:** o personagem para na beirada das plataformas.
- **Descer com segurança:** andando devagar na beira, aperte o botão de usar. Na plataforma alta ele se pendura e solta; na baixa, dá um pulinho.

### Imagem
- **Widescreen de verdade:** mostra mais cenário dos lados, em vez de esticar a imagem 4:3.
- **60 quadros por segundo**, com uma imagem intermediária entre os quadros do jogo.
- **Modelos mais redondos**, com luz e contorno.
- **Cabelos refeitos** do Reinhardt e da Carrie (pede o pacote HD).
- **Letras em alta definição** no lugar das borradas.
- Resolução interna, suavização, filtros e texturas HD ajustáveis no launcher.

### Tela e orientação
- **Barra de vida e especial nova**, com vida do chefe centralizada.
- **Minimapa** com guia do próximo objetivo, incluindo a ordem das alavancas. Pode ser desligado.
- **Tutorial curto** em jogo novo, com cada aviso na hora em que ele é útil.
- Tamanho da HUD ajustável.

### Português
- Falas, placas, itens e menus em **português do Brasil**, com opção de voltar ao inglês original.

### Controles e menus
- **Teclado e mouse ou controle**, com troca automática conforme o que você usa.
- Controle reconhecido ao conectar, e os botões certos aparecem na tela.
- Menus com mouse e opção de **sair do jogo**.
- **Pular cenas** quando quiser.

### Desempenho e correções
- Menos lentidão nas cenas pesadas do N64.
- Som refeito para reduzir estalos e engasgos.
- Portas corrigidas: o personagem não some mais nem fica preso nelas.
- Correção de travamentos e falhas ao fechar o jogo e trocar de fase.

### Launcher
- Vídeo, som, câmera, controles, minimapa, idioma, cheats e [ORIGINAL MODE](#original-mode) em um só lugar, com as configurações salvas entre uma partida e outra.

## ORIGINAL MODE

Uma página do launcher para jogar como no Nintendo 64. Ao ligar, saem todas as melhorias: câmera, barra de vida, modelos, texturas e comandos voltam a ser os originais, com 30 quadros por segundo e as lentidões da época. Ao desligar, tudo volta **como você tinha deixado**.

Cada item abaixo é opcional:

| Opção | Escolhas |
|---|---|
| Tradução para português | ligada ou desligada |
| Texturas em HD | ligadas ou desligadas |
| Resolução | original (240p) até 8x |
| Tirar o serrilhado | desligado, FXAA ou MSAA 2x, 4x e 8x |
| Formato da tela | 4:3 com faixas pretas, esticado ou widescreen de verdade |

### Controle de Nintendo 64

Ligue o controle por um adaptador USB, ou use um compatível com PC, e clique em **Configurar**. O assistente mostra o desenho do controle, pede um botão por vez e diz o que cada um faz no jogo. Depois dá para testar os botões no desenho e ajustar a **zona morta** e a **sensibilidade** do analógico.

| Nintendo 64 | Ação |
|---|---|
| Analógico | andar e correr |
| A | pular |
| B | atacar |
| Z | agachar |
| R | travar a mira |
| C para cima | mudar a câmera |
| C para baixo | usar a arma secundária |
| C para a esquerda | ataque curto |
| C para a direita | pegar itens, abrir portas |
| Start | pausa e itens |

Sem controle de N64, um controle comum funciona nos lugares mais parecidos. O assistente foi testado com um controle simulado; se o seu não funcionar, conte em **Issues** qual é o modelo.

## Controles

### Teclado e mouse

| Tecla | Ação |
|---|---|
| W A S D | andar |
| Shift | correr mais rápido |
| Ctrl esquerdo | andar devagar, sem cair |
| Espaço | pular; esquivar durante a mira |
| C | abaixar e deslizar |
| Botão esquerdo | atacar |
| Botão direito | mira precisa, sobre o ombro |
| Botão do meio | trocar o lado da mira |
| Q | travar no inimigo e soltar |
| Roda do mouse | trocar de alvo |
| E | pegar item |
| Tab | trocar a arma secundária |
| G | especial, com a barra cheia e o personagem parado |
| 1 | câmera 3D livre |
| 2, 3, 4 | câmeras originais: Normal, Ação e Batalha |
| M | ligar e desligar o minimapa |
| Enter | inventário; pular cena |
| Esc | voltar, nos menus |
| Alt+Enter | tela cheia |

### Controle

| PlayStation | Xbox | Switch | Ação |
|---|---|---|---|
| Analógico esquerdo | igual | igual | andar |
| Analógico direito | igual | igual | câmera; com um inimigo travado, troca de adversário |
| X | A | B | pular |
| Círculo | B | A | abaixar e deslizar |
| Quadrado | X | Y | pegar e usar; sem nada por perto, ataque curto |
| Triângulo | Y | X | especial, com a barra cheia e parado |
| R2 | RT | ZR | atacar |
| L2 | LT | ZL | mira precisa |
| R1 | RB | R | arma secundária |
| L1 | LB | L | andar devagar |
| L3 | L3 | L3 | correr, andando; mostrar ou esconder o minimapa, parado |
| R3 | R3 | R3 | travar no inimigo |
| Direcional ↑ | igual | igual | trocar a arma secundária |
| Direcional ↓ | igual | igual | trocar a câmera |
| Direcional ← → | igual | igual | trocar de adversário, com a mira travada |
| Options | Menu | + | menu do jogo |

Cada ação pode ir para outro botão na página **Controle** do launcher. No jogo, **Opções > Ajustar Botões** mostra os botões ou as teclas que você está usando.

## Compilar

Só para quem quer mexer no código. Precisa do Visual Studio Build Tools (C++ x64) e, na pasta do projeto, de uma instalação do jogo.

```
modding\build.bat
modding\install.bat
```

Detalhes de cada mod em [modding/README.md](modding/README.md). O `modding\instalador\montar.py` gera o instalador, com a ROM retirada do executável e a conferência de que nenhum pedaço dela ficou no pacote.

## Créditos e licença

- Base do projeto: [Spacefarer Retro Remasters](https://github.com/spacefarergames/CV64-Recomp) (CV64 Recomp)
- Melhorias: Toca do Tatu
- Emulação: [Rosalie's Mupen GUI](https://github.com/Rosalie241/RMG), Mupen64Plus e GLideN64
- Pesquisa do jogo: [decompilação do CV64](https://github.com/k64ret/cv64)

Código sob a [GPL-3.0](LICENSE). Castlevania é marca da Konami; este projeto não tem ligação com a Konami nem com a Nintendo.
