# 🕷️ Ícones

**Homem-Aranha com teia e física de verdade, e outros personagens icônicos, no GTA VI.**

Addon do **[Buzzacaro Menu](https://github.com/Buzzacar0/buzzacaro-menu)** para GTA VI (Xbox 1.0.2.1 no PC). Feito pelo **Buzzacaro** para os vídeos do canal.

[![Baixar](https://img.shields.io/github/v/release/Buzzacar0/icones?label=baixar&style=for-the-badge)](../../releases/latest)

> Não inclui nenhum arquivo do jogo. GTA VI é marca da Take-Two Interactive; este projeto não tem ligação com a Rockstar Games.

## O que faz

- **Homem-Aranha**: balanço de teia nos prédios, puxão, tiro de teia que atordoa e prende NPCs na parede, super pulo e escalada automática de paredes, com física a 60 Hz.
- **Motor de pose 3D**: as animações (`.vian`) são aplicadas direto no esqueleto do personagem, antes do jogo desenhar (hook do `eval_pose`, a mesma técnica do VI-Emotes). O braço aponta para onde a teia grudou.
- **Teia 3D** visível, som da teia (sintetizado, ou o seu WAV).
- **Troca de personagem**: Homem-Aranha, Davy Jones, Ghost, Master Chief, ou de volta a Jason/Lucia.

## Teclas e menu

| Ação | Teclado | Xbox | PlayStation |
|---|---|---|---|
| Balanço de teia (mire num prédio e segure) | **E** | RB | R1 |
| Puxão de teia | **Q** | LB + RB | L1 + R1 |
| Atirar teia em NPC (1º atordoa, 2º prende) | **G** | B | Círculo |
| Super pulo (no chão ou na parede) | **Espaço** / **F** | A | X |
| Correr na parede | **Shift** / **C** | RT | R2 |

Menu: **F4 > Addons > Ícones** (personagem, força do balanço e do pulo, alcance da teia, teia 3D, som, auto-escalar).

## Requisitos

- GTA VI no PC, build **Xbox 1.0.2.1**, rodando no [Vodka](https://github.com/skuza-oss/vodka)
- [ViceHook](https://github.com/0x000NULL/vicehook) (`ViceHook.dll` na pasta `mods`)
- **[Buzzacaro Menu](https://github.com/Buzzacar0/buzzacaro-menu)** (o `Kerosene.asi` na pasta `mods`): o addon aparece dentro dele

## Instalação

1. Baixe o zip em [Releases](../../releases/latest).
2. Copie `Icones.asi` para a pasta `mods` do jogo, ao lado do `Kerosene.asi` (Buzzacaro Menu).
   Opcional: a pasta `Icones_Anims` (veja abaixo).
3. Abra o jogo (ou aperte **Insert** com ele aberto para recarregar). No jogo: **F4 > Addons**.

## Modelos e animações: cada um gera os seus

Este repositório **não traz** modelos do Homem-Aranha, do Halo ou de qualquer outro jogo/filme, nem as animações do Mixamo. O addon troca o seu personagem por um ped do próprio jogo; para ele ter a cara do personagem, gere os seus com as ferramentas [peds-novos](https://github.com/Buzzacar0/peds-novos), [veiculos-novos](https://github.com/Buzzacar0/veiculos-novos) e [animacoes](https://github.com/Buzzacar0/animacoes).

As animações do balanço ficam numa pasta `Icones_Anims` ao lado do `Icones.asi`:

```
mods\Icones.asi
mods\Icones_Anims\start_swinging.vian, swinging.vian, swing_to_land.vian, low_crawl.vian,
                   wall_crash.vian, front_flip.vian, air_pose.vian, wall_idle.vian
```

Sem elas, a teia e a física funcionam, só sem as poses. Para o som, ponha `teia.wav`, `teia_puxao.wav` e `teia_tiro.wav` (WAV PCM) na mesma pasta.

## Compilar

Precisa do Visual Studio 2022 (ou Build Tools) com **Desenvolvimento para desktop com C++**. Dê dois cliques em `build.bat`: sai `Icones.asi` na mesma pasta. O SDK do ViceHook já vem em `vicehook/`.

## Créditos

- [VI-Emotes](https://github.com/skicarver522/VI-Emotes), de VI Emotes Contributors (MIT): o motor de pose (`pose_core.hpp`) e a técnica do hook do `eval_pose`. Aviso em `THIRD-PARTY.md`.
- [ViceHook](https://github.com/0x000NULL/vicehook), de Ethan Aldrich (MIT): o SDK em `vicehook/` mantém a licença e o aviso dele; os nomes dos natives vêm do NativeDB do [ScriptHook VI](https://github.com/modpapi/scripthook-vi) (CC BY 4.0, `vicehook/LICENSE-nativedb`).
- [Kerosene](https://github.com/ACDevkit/Kerosene), de ACDevkit e colaboradores (MIT): a API de addons (`kerosene_addon.h`, `LICENSE-Kerosene.txt`), base do Buzzacaro Menu.

## Licença

MIT. Veja `LICENSE`.
