# ucp — cópia, recorte e cola universais (estilo Omarchy)

Cópia, recorte e cola **universais** com detecção de terminal, ao estilo do
Omarchy, usando **Super+C / Super+X / Super+V**:

| Foco              | Copiar       | Recortar      | Colar        |
|-------------------|--------------|---------------|--------------|
| Terminal          | Ctrl+Shift+C | Ctrl+Shift+X  | Ctrl+Shift+V |
| Outro aplicativo  | Ctrl+C       | Ctrl+X        | Ctrl+V       |

Funciona em **GNOME (Wayland)** e em **KDE Plasma (Wayland/X11)**.

## Como funciona

1. **Detecção da janela ativa**
   - **GNOME:** o helper `ucp-active` consulta o barramento de acessibilidade
     (AT-SPI), que é o mesmo mecanismo usado por leitores de tela. Uma extensão
     opcional do GNOME Shell (`gnome/ucp-active-window@ucp.local`) mantém o
     `ucp-agent` atualizado com o `WM_CLASS` real; quando ela está ativa, a
     detecção é instantânea e não depende de AT-SPI.
   - **KDE:** o script KWin (`kwin/ucp-active-window`) empurra a janela ativa
     para o `ucp-agent`.
2. **ucp-agent** — daemon C com o objeto D-Bus `org.kde.kwin.Scripted`
   (`/Bridge`). Recebe `UpdateActiveWindow(json)` e responde `GetActive()`.
3. **ucp** — CLI que decide o acorde (terminal-aware) e chama o injetor.
   Se não conseguir detectar a janela ativa, **aborta** em vez de arriscar
   mandar `Ctrl+C` para um terminal.
4. **Injeção de teclas** — `ucp-inject`, um teclado virtual via `/dev/uinput`.
   Funciona em qualquer compositor, inclusive Wayland, sem depender de
   `wtype`/`ydotool`.

## Layout

```
bin/ucp                       CLI principal (copy|cut|paste)
bin/ucp-active                detecção da janela ativa (AT-SPI / agente)
bin/ucp-gnome-setup           registra atalhos e a extensão no GNOME
bin/ucp-global                daemon opcional via portal GlobalShortcuts
src/ucp-inject.c              teclado virtual uinput
src/ucp-agent.c               agente D-Bus (libdbus)
kwin/                         ponte KWin (KDE)
gnome/                        extensão GNOME Shell (ponte opcional)
install.sh                    instala tudo + atalhos + autostart
tests/                        testes isolados e teste ao vivo
```

## Instalar

```sh
./install.sh
```

O instalador:

- instala dependências via `apt` (gcc, libdbus, AT-SPI, etc.);
- compila `ucp-inject` e `ucp-agent`;
- libera `/dev/uinput` para o usuário (udev `uaccess` + `setfacl`, e adiciona
  o usuário ao grupo `input`);
- registra **Super+C/X/V** como atalhos personalizados do GNOME (preservando
  atalhos existentes, como `omarchy-vm-fullscreen`);
- instala a extensão opcional e o autostart do `ucp-agent`.

### GNOME

Os atalhos já funcionam **na sessão atual**. A extensão nativa do GNOME só é
carregada no próximo login (o GNOME descobre extensões apenas na inicialização).
Até lá, a detecção usa AT-SPI, que já está habilitado pelo instalador.

Depois de um novo login, a extensão passa a alimentar o agente e a detecção
fica mais rápida e estável.

### KDE

Faça logout/login para carregar o script KWin e o grupo `input`. Confira os
atalhos em *System Settings → Shortcuts → Custom Shortcuts*.

## Testes

```sh
tests/test-injector.sh       # valida a injeção uinput no kernel (evtest)
tests/test-xvfb.sh           # valida lógica + entrega numa tela virtual (Xvfb)
tests/test-live-session.sh   # valida a sessão atual (não injeta por padrão)
tests/test-embedded-terminal.sh  # heurístico de terminal embutido (Orca)
```

Para um teste real de digitação (escreve `ucp-live-test` na janela focada):

```sh
UCP_LIVE_TYPE=1 tests/test-live-session.sh
```

Verificação manual sem injetar teclas:

```sh
UCP_DRYRUN=1 ucp copy    # mostra a classe detectada e o acorde escolhido
ucp-active               # mostra a janela ativa em JSON
```

## Notas

- `Super+Ctrl+V` (histórico de clipboard) não faz parte do projeto: no KDE o
  Klipper cuida disso; no GNOME, use o histórico do próprio aplicativo.
- Requer: gcc, libdbus-1-dev, python3-pyatspi, `wl-clipboard` (e `xclip` em
  X11) e acesso a `/dev/uinput` (grupo `input` ou regra udev).
- Em terminais, o acorde com `Shift` evita que `Ctrl+C` interrompa o processo
  em execução. Por isso o projeto nunca injeta `Ctrl+C` quando não sabe qual é
  a janela ativa.
- **Terminal embutido** (ex.: Orca): o AT-SPI reporta o app (`orca-ide`), não
  o painel de terminal, então a detecção normal diria "não é terminal". Para
  copiar nesses apps, o `ucp` tenta `Ctrl+Shift+C` e só recorre a `Ctrl+C` se
  a área de transferência não mudar (caso típico: foco no editor). Sem
  seleção no terminal, o comportamento é o de antes. A lista está em
  `~/.config/ucp/config` (`EMBEDDED_TERMINAL_APPS`; vazio desliga). O colar
  usa `Ctrl+V`, que funciona no terminal e no editor. A confirmação não usa
  espera fixa: consulta a área de transferência em intervalos curtos e sai
  assim que ela muda.
- A extensão do GNOME é opcional: sem ela o `ucp` continua funcionando via
  AT-SPI.
