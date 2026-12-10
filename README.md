# Br Waypoint

Br Waypoint — cliente para Git do Br OS. O repositório é uma pasta, e o Git trabalha por trás.

Navega pelas pastas como o Dolphin e mostra o estado de cada arquivo; envia, recebe, mostra o histórico e resolve conflitos com o `git` do sistema, sem guardar senhas e mostrando cada comando que executa. Disponível em 13 idiomas.

## Estrutura

| Pasta | Conteúdo |
|---|---|
| `source/` | código-fonte (CMake, C++20, Qt6 e KDE Frameworks 6) |
| `packaging/` | `build.sh` (compila e monta o `dist/`) e `deploy.sh` (instalador) |
| `docs/` | estado das traduções |
| `build/` | gerado: intermediários do CMake (fora do Git) |
| `dist/` | gerado: pacote pronto para instalar (fora do Git) |

## Compilar

Dependências de compilação no Br OS 13 (Debian 13 trixie):

```bash
sudo apt-get install cmake ninja-build pkgconf gettext extra-cmake-modules qt6-base-dev libkf6kio-dev libkf6xmlgui-dev libkf6i18n-dev libkf6config-dev libkf6coreaddons-dev libkf6widgetsaddons-dev libkf6pty-dev libkf6colorscheme-dev libkf6configwidgets-dev
```

Compilar, rodar os testes e montar o `dist/`:

```bash
packaging/build.sh
```

Opções: `--clean` apaga `build/` e `dist/` antes; `--release` gera também o `.tar.gz`; `--update-pot` atualiza o modelo de tradução e mescla os `.po`.

## Instalar

```bash
sudo dist/deploy.sh
```

Desinstalar:

```bash
sudo /opt/br-waypoint/deploy.sh --uninstall
```

## Licença

GPL-3.0-or-later. O texto completo está em [LICENSE](LICENSE).
