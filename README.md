# LeviClef — experimental

Fork de [LeviBatone](https://github.com/sang765/levibatone), mantido por
[@jayffc](https://github.com/jayffc), para automacao de Minecraft Bedrock
no Android com LeviLauncher e compilacao pelo Termux.

## Estado do projeto

Codigo em desenvolvimento e testes. Este snapshot registra o codigo presente
no aparelho no momento da publicacao. Houve relatos de travamentos ao abrir
menus e falhas no crafting, na fornalha, na coleta e na organizacao da hotbar.
Nao e uma versao estavel e ainda nao zera Minecraft automaticamente.

As alteracoes foram desenvolvidas de forma iterativa com assistencia de IA.
Testes locais com simulacoes nao substituem testes no Minecraft real.

## Areas em desenvolvimento

- Fabricacao nativa, leitura de inventario e organizacao da hotbar.
- Navegacao, mineracao e verificacao de coleta de itens.
- Reutilizacao de bancadas e fornalhas.
- Planejamento de recursos, comida e preparacao para progressao.

## Compilacao no Termux

A compatibilidade depende da versao exata do Minecraft e dos offsets nativos.
A base foi direcionada ao Minecraft Bedrock 1.26.60 arm64 via LeviLauncher.
Veja [a documentacao original](README.upstream.md) para detalhes da base.

As dependencias fmt e EnTT precisam ser obtidas separadamente em third_party/.
Os headers do preloader tambem precisam estar disponiveis. No ambiente do
mantenedor, a compilacao foi executada com:

```bash
export PRELOADER_INCLUDE="$HOME/sdk-preloader/include"
./build.sh
```

O repositorio nao inclui o APK nem a biblioteca proprietaria do Minecraft.

## Creditos e licenca

Veja [CREDITS.md](CREDITS.md) e [NOTICE](NOTICE). Os avisos originais foram
preservados. Este fork mantem a LGPL-3.0 da base, conforme [LICENSE](LICENSE).
Os componentes de terceiros conservam suas respectivas licencas.
