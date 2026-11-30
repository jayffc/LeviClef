# LeviClef — desenvolvimento experimental

Fork de [LeviBatone](https://github.com/sang765/levibatone), mantido por
[@jayffc](https://github.com/jayffc), para automação de Minecraft Bedrock
arm64 pelo LeviLauncher. Inspiração adicional no AltoClef para tarefas de
recursos e progressão. Não é um porte completo do AltoClef e não zera o jogo
automaticamente no estado atual.

## Como obter o mod sem compilar no aparelho

O workflow **Validate and build** executa em pushes de qualquer branch, pull
requests e acionamento manual. Ele roda os testes de host e, depois, compila
com o Android NDK. Se o GitHub tiver desabilitado Actions por ser um fork,
habilite os workflows uma vez na página Actions do seu próprio repositório.

Abra uma execução aprovada do workflow e baixe o artefato `LeviClef-dev-<sha>`.
Extraia `LeviBatone.levipack`. O nome do pacote/identificador da base é mantido
para preservar a instalação e as configurações existentes.

Os pacotes de desenvolvimento são experimentais. A evidência de validação e
as limitações estão em [docs/TESTING.md](docs/TESTING.md).

## Instalação e comandos

1. Feche o Minecraft antes de substituir o mod.
2. Importe `LeviBatone.levipack` na área de mods do LeviLauncher e habilite-o.
3. Abra um mundo de teste da versão compatível e o painel LeviBatone/LeviClef.
4. No campo **Command**, escreva o comando com `!` no início e `;` no fim.
5. Feche o painel para devolver o controle ao jogo. Use **STOP** para interromper.

Para repetir exatamente o mesmo comando, use STOP antes ou apague o campo
antes de redigitá-lo; o painel ignora valores idênticos consecutivos.

Exemplos:

| Comando | Objetivo |
| --- | --- |
| `!stop;` | Interromper a tarefa atual |
| `!inventory;` | Ler os primeiros slots do inventário |
| `!count iron_ingot;` | Consultar uma quantidade |
| `!craft wood_planks 4;` | Solicitar tábuas pela cadeia de recursos |
| `!craft wooden_pickaxe 1;` | Solicitar uma picareta de madeira |
| `!smelt iron_ingot 1;` | Solicitar ferro fundido e suas dependências |
| `!mine coal_ore 8;` | Minerar carvão |
| `!food 16;` | Preparar uma reserva de comida |
| `!netherprep;` | Planejar os suprimentos de preparação para o Nether |
| `!endprep;` | Planejar os suprimentos de preparação para o End |
| `!netheriteprep;` | Planejar os materiais de uma melhoria para netherita |
| `!uistatus;` | Consultar o diagnóstico da interface |

As contagens de crafting indicam a quantidade total desejada, não garantem
uma nova pilha adicional. A automação de sobrevivência deve estar habilitada;
se necessário, use `!invauto on;` antes de iniciar uma tarefa.

Há passos ainda manuais, como obter itens não suportados, localizar estruturas,
construir/atravessar o portal, aplicar melhorias de ferraria e lutar com o
Dragão. As estações são reutilizadas/recolhidas quando possível. A hotbar
pode ser reorganizada guardando um item no inventário principal; isso exige
um espaço vazio nele quando a hotbar estiver cheia. O bot não descarta itens
para forçar uma troca.

## Compatibilidade e estado

O alvo verificado da base é Minecraft Bedrock 1.26.60 arm64. Os offsets e as
assinaturas são específicos de versão; isso não implica suporte a outras
versões do Minecraft ou a outros launchers.

A V40 teve crafting, menus e hotbar confirmados pelo usuário sem o crash
anterior. A branch de desenvolvimento acrescenta tratamento para terreno
irregular e callback próprio da fornalha, ainda sem confirmação no jogo.

## Desenvolver e validar

```bash
python3 scripts/test_host.py
python3 scripts/build_android.py --ndk /caminho/android-ndk-r28c --fetch-deps
```

Veja [CONTRIBUTING.md](CONTRIBUTING.md) e [docs/TESTING.md](docs/TESTING.md).
A documentação original da base permanece em [README.upstream.md](README.upstream.md).

## Créditos e licença

Preservados em [CREDITS.md](CREDITS.md), [NOTICE](NOTICE), [LICENSE](LICENSE)
e [COPYING.GPLv3](COPYING.GPLv3). A base usa LGPL-3.0; componentes de terceiros
conservam suas licenças. O desenvolvimento é assistido por IA e os testes de
host não substituem a validação no jogo real.
