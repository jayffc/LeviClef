# Como colaborar

Abra issues com a versão exata do Minecraft/launcher, versão do mod, comando,
resultado esperado e resultado observado. Quando disponíveis, anexe os eventos
JSONL correspondentes. Não publique APK ou biblioteca do Minecraft.

Para contribuir com código:

1. Crie uma branch a partir da branch padrão atual do fork.
2. Faça a mudança e acrescente um caso que reproduza o problema.
3. Execute `python3 scripts/test_host.py`.
4. Para alterações nativas, faça a cross-compilação descrita em `docs/TESTING.md`.
5. Envie um pull request indicando quais validações foram realmente executadas.

Teste o módulo de produção, não uma função copiada ou extraída dele para o
arquivo de teste. Substitua apenas as fronteiras externas (motor, sistema e
relógio). Novos hooks precisam de assinatura única, ABI tipada e evidência de
origem; não execute mutações enquanto um getter devolve uma pilha de itens.

Preserve LICENSE, COPYING.GPLv3, NOTICE e os créditos do upstream e das demais
referências. A branch principal não deve receber uma alegação de estabilidade
baseada apenas em mocks ou em uma compilação que passou.
