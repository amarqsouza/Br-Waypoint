# Estado das traduções

Os textos-fonte (msgids) ficam em inglês; o modelo é `source/po/br-waypoint.pot`. As traduções iniciais foram geradas por IA e precisam de revisão de falante nativo.

Estados possíveis: "não iniciado", "gerado por IA, aguardando revisão" ou "revisado por <nome>, <data>".

| # | Idioma | Código | Estado |
|---|---|---|---|
| 1 | Inglês | `en` | idioma-fonte |
| 2 | Chinês simplificado | `zh_CN` | gerado por IA, aguardando revisão (textos do M0 ao M7) |
| 3 | Hindi | `hi` | gerado por IA, aguardando revisão (textos do M0 ao M7) |
| 4 | Espanhol | `es` | gerado por IA, aguardando revisão (textos do M0 ao M7) |
| 5 | Francês | `fr` | gerado por IA, aguardando revisão (textos do M0 ao M7) |
| 6 | Bengali | `bn` | gerado por IA, aguardando revisão (textos do M0 ao M7) |
| 7 | Português (Brasil) | `pt_BR` | gerado por IA, aguardando revisão (textos do M0 ao M7) |
| 8 | Russo | `ru` | gerado por IA, aguardando revisão (textos do M0 ao M7) |
| 9 | Indonésio | `id` | gerado por IA, aguardando revisão (textos do M0 ao M7) |
| 10 | Alemão | `de` | gerado por IA, aguardando revisão (textos do M0 ao M7) |
| 11 | Japonês | `ja` | gerado por IA, aguardando revisão (textos do M0 ao M7) |
| 12 | Marati | `mr` | gerado por IA, aguardando revisão (textos do M0 ao M7) |
| 13 | Italiano | `it` | gerado por IA, aguardando revisão (textos do M0 ao M7) |

## Como atualizar

```bash
packaging/build.sh --update-pot
```

Extrai os textos do código para o `.pot` e mescla em cada `.po` sem criar entradas fuzzy. Ao fim, mostra quantas mensagens de cada idioma estão traduzidas.

## Além do app

- Os arquivos `.desktop` (menu de aplicativos e entradas do Dolphin, em `source/data/`) trazem `Name`, `GenericName`, `Comment` e `Keywords` nos 13 idiomas, no próprio arquivo. Também foram gerados por IA.
- Menus e diálogos que vêm do KDE (visualização de pastas, diálogos de arquivo, ações padrão) usam as traduções do próprio KDE.

## Como revisar

Abra `source/po/<código>/br-waypoint.po` no Lokalize ou no Poedit. Corrija o texto e mantenha os marcadores `%1`, `%2`, a letra de atalho `&` e as quebras de linha. Não marque entradas como fuzzy. Depois, mude o estado do idioma na tabela acima para "revisado por <nome>, <data>".
