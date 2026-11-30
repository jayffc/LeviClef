# Validação do LeviClef

O desenvolvimento tem quatro níveis de evidência distintos. Um teste de host
ou uma compilação Android não prova que uma interação funcionou no Minecraft.

| Nível | O que executa | O que não comprova |
| --- | --- | --- |
| Host | Os módulos C++ de produção, com ASan/UBSan e adaptadores para as chamadas externas | ABI ou hooks no processo real do jogo |
| Binário local | Assinatura única, RTTI e entrada virtual registradas para a fornalha | Estado de uma tela em execução |
| Android | Todas as unidades C++ com NDK r28c, libc++ e headers reais; linkagem e pacote arm64 | Instalação e comportamento no aparelho |
| Minecraft | Abertura de telas, inventário, crafting, forno e terreno real | Outras versões/ABIs não testadas |

## Testes sem compilar no celular

```bash
python3 scripts/test_host.py
```

Requer compilador C++20 e zlib no computador. O runner compila os arquivos
reais de produção; não recorta funções do código e não testa uma cópia da
implementação. Os adaptadores simulam apenas o motor do jogo, o preloader,
a fonte de blocos e o relógio. Não há hook visual nem ação executada em getter.

ASan e UBSan ficam habilitados. LeakSanitizer fica desabilitado por padrão
porque alguns executores usam ptrace; isso não equivale a verificar vazamentos.
É possível definir `ASAN_OPTIONS=detect_leaks=1` em um host compatível.

Os casos incluem callbacks ausentes, cancelamento em troca/fechamento de tela,
receitas esparsas, rejeição de dados alterados, reentrada, falha de instalação
de hook, leitura passiva, callback específico de fornalha sem seleção de slot,
colocação com atualização atrasada, apoio alternativo/desnível e rotas sem
escavação durante reposicionamento. Também há testes de inventário, progressão,
NBT, Litematic, logs JSONL e empacotamento.

## Compilação Android fora do aparelho

```bash
python3 scripts/build_android.py --ndk /caminho/android-ndk-r28c --fetch-deps
```

As revisões de preloader, fmt e EnTT são fixadas no script. A biblioteca
`libpreloader.so` gerada no diretório de build é apenas um stub de importação
para a linkagem, e **não é incluída no pacote**. O runtime real é fornecido pelo
launcher. Símbolos indefinidos do aplicativo continuam causando erro de link.

O pacote inclui apenas a biblioteca do mod, manifesto, ícone e fonte já usados
pela base. Não inclui APK ou biblioteca proprietária do Minecraft. O arquivo
`build-info.json` registra compilador, revisões, commit e hash do mod.

## Verificação opcional do binário local

```bash
python3 verify/native_ui.py /caminho/local/libminecraftpe.so
```

O arquivo precisa corresponder ao SHA-256 em `docs/abi/furnace-arm64.json`.
O verificador usa apenas a biblioteca padrão do Python, não distribui o jogo e
não deve aceitar silenciosamente outra versão. Atualizar padrões exige nova
evidência do binário e teste no runtime.

## Diagnósticos persistentes

Os eventos são gravados em `data/diagnostics/events.jsonl` dentro do diretório
do mod e também na tag `LeviClef` do logcat. O diretório raiz do mod varia
conforme a instalação do launcher. Os arquivos de log rodam ao atingir 1 MiB,
retendo um arquivo anterior. Não é necessário capturar a mensagem do HUD em
um único frame.

Cada pedido nativo registra identificador, geração de tela, entrada na fila,
leitura, transferência/fabricação, cancelamento ou timeout. Uma ação expirada
não pode ser reaproveitada em outra tela. As mensagens do bot incluem as
causas de falha na colocação de estações.

## Matriz de runtime

- V40: usuário confirmou abertura de menus, crafting e organização da hotbar
  sem o crash anterior no S20 FE.
- V40: usuário relatou falha na colocação em terreno irregular e pausa da
  fornalha por ausência de contexto seguro.
- Desenvolvimento 1.6.1-dev: as correções têm testes de host, evidência estática
  e cross-compilação Android; a nova rodada ainda exige validação no Minecraft.

Os artefatos da branch de desenvolvimento são experimentais. CI verde não deve
ser apresentado como confirmação de que o jogo foi zerado ou de que os hooks
funcionam em qualquer versão.

### 1.6.2-dev survival transitions

- Supply roots are retained independently of transient mining/crafting/smelting
  state. Verified checkpoints reset bounded continuation retries. Missing pickup
  confirmation gets delayed inventory checks; failure stays visibly paused.
- Preparation gathers a batch of 16 logs below eight plank equivalents. Torch
  stock refills to 32 below four; owned torches use native hotbar rearrangement.
  Walking can pause for lighting without discarding its route.
- Live jump clearance includes the player's width under adjacent overhangs.
- Empty recipe books finish their scan and retry from zero, matching V40.
- Defense also runs between supply checkpoints and during pickup; missing swords
  fall back to a hotbar axe/pickaxe. Monster filtering still needs runtime testing.
- Required phone checks: smelt -> next supply action; coal pickup -> next action;
  torch in main inventory -> hotbar -> verified placement; low ceiling detour;
  nearby hostile -> defend -> resume. Host tests do not certify these interactions.

### 1.6.3-dev inventory and equipment

Owned replacement tools and crafted tool upgrades request native hotbar transfer
before continuing a parent supply goal. A ten-tick mining check detects a missing
selected tool; without a spare it replans the retained preparation goal rather
than treating tool breakage as completion. Newly owned armor is transferred one
piece at a time and verified in the native `armor_items` collection (four slots).
Verified equipped pieces count toward preparation milestones. Armor replacement
stores the old piece first and verifies item conservation after closing inventory;
golden boots take priority for Nether preparation without repeatedly swapping back.
The collection name exists in the supplied Minecraft binary; transfer routing and
live equipment behavior still require runtime validation. No screen coordinates
or new memory-write offsets are introduced.

### 1.6.4-dev survival audit and cave return

| Routine reviewed | Change / existing boundary | Validation |
| --- | --- | --- |
| Food search navigation | Uses the regular terrain-aware route executor; preserves hunt checkpoint across travel | Android compile; runtime pending |
| Cave return | 512 observed breadcrumbs, dimension isolation, monotonic reverse cursor; blocked return falls back to bounded ascending waypoints | Production return-route host tests |
| Building a route | Adjacent stair supports, one verified placement then replan; main-inventory blocks requested when hotbar lacks them | Actual World/Pathfinder tests |
| Hazards/headroom | Reject liquid, unknown supports, occupied feet placements and low overhead clearance | Actual World/Pathfinder tests |
| Unreachable animals/routes | Reject nearby failed targets, bounded alternative attempts, per-waypoint deadline | Android compile; runtime pending |
| Inventory/tool checkpoints | Failed hotbar transfers pause once; broken tools retain supply root | Native bridge/progression host tests; runtime pending |
| Crafting/smelting | Keep existing safe callback boundaries and inventory-gain verification; failed UI phase is labelled paused | Native bridge host tests; runtime pending |
| Stop/world changes | Cancel also recognizes a paused supply root; breadcrumbs are reset on dimension/world change | Return-route host tests; Android compile |

This is a bounded review of survival task transitions and shared navigation,
not a claim that every Minecraft interaction is runtime-tested. Open-sky detection
requires a known clear column to Overworld height 320 (leaf canopy tolerated);
unknown or obstructed columns do not count as a verified surface location.
Escaping still requires loaded terrain, reachable support faces and suitable
owned tools/blocks. Impossible cases retain an explicit reason instead of
announcing completion. No direct shaft digging or coordinate UI clicks are added.
