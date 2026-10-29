# MCHOSE Control for Linux (A7 V2 Ultra / PAW3950)

Utilitário nativo, minimalista e responsivo em **C + GTK3** para controle completo do mouse gamer **MCHOSE A7 V2 Ultra** (e linha compatível com sensor **PAW3950** / protocolo `VID 0x3837`) no Linux, sem depender de navegador WebHID ou máquinas virtuais.

---

## ✨ Recursos

- **Interface Minimalista e Responsiva**: Layout limpo em modo escuro, com rolagem adaptativa e gravação automática na memória *onboard* do mouse e em `~/.config/mchose-a7/config.ini`.
- **Controle de Sensibilidade (DPI)**:
  - Seleção rápida de **1 a 6 níveis ativos** de DPI (50 a 42.000 DPI em passos de 50).
  - Oculta automaticamente os níveis inativos para manter a tela limpa.
  - Suporte a **Eixos X e Y independentes**.
- **Taxa de Atualização (Polling Rate até 8000 Hz)**:
  - Suporte nativo a **125 Hz, 500 Hz, 1000 Hz, 2000 Hz, 4000 Hz e 8000 Hz** (tanto no receptor 2.4G Nano 8K quanto via cabo USB).
- **Ajustes do Sensor PAW3950**:
  - **LOD (Lift-Off Distance)**: `0.7 mm`, `1.0 mm` e `2.0 mm`.
  - **Modos de Desempenho**: `Normal`, `E-Sports` e `20.000 FPS Ultra`.
  - **Filtros**: *Motion Sync*, *Angle Snapping* (Correção Linear) e *Ripple Control*.
  - **Ajustes Finos**: Tempo de *Debounce* dos cliques (`0` a `30 ms`), rotação de ângulo do sensor (`-28°` a `+28°`) e tempo de hibernação (*Sleep*).
- **Mapeamento de Botões e Perfis Onboard**:
  - Alternância entre os **3 Perfis Onboard** do mouse.
  - Remapeamento dos 5 botões para cliques, rolagem, ciclo de DPI, controles de mídia e atalhos de teclado.
- **Persistência entre Reinicializações (Windows / Linux)**:
  - Inclui modo de linha de comando (`--apply-saved` e `--status`) para restaurar automaticamente sua configuração favorita ao iniciar a sessão no Linux.

---

## 🚀 Instalação e Compilação

### 1. Dependências

- **Arch Linux / Manjaro / CachyOS**:
  ```bash
  sudo pacman -S base-devel gtk3
  ```
- **Ubuntu / Debian / Linux Mint / Pop!_OS**:
  ```bash
  sudo apt install build-essential libgtk-3-dev pkg-config
  ```
- **Fedora**:
  ```bash
  sudo dnf install gcc make gtk3-devel pkgconf-pkg-config
  ```

### 2. Compilar

```bash
git clone https://github.com/A-jota07/mchose-a7-linux.git
cd mchose-a7-linux
make
```

### 3. Configurar Permissão USB (`udev`)

Para permitir que o aplicativo se comunique com o receptor 2.4G / cabo USB (`/dev/hidraw*`) sem precisar de `sudo`:

```bash
./install-udev.sh
```

---

## 🖥️ Uso

### Interface Gráfica (GUI)
```bash
./mchose-a7-control
```

### Linha de Comando (CLI)
Exibir status atual do mouse, bateria, firmware, DPI e Polling Rate no terminal:
```bash
./mchose-a7-control --status
```

Reaplicar silenciosamente a última configuração salva (ideal para *Autostart* do sistema):
```bash
./mchose-a7-control --apply-saved
```

---

## 🔧 Protocolo USB HID (`VID 0x3837`)

O projeto implementa nativamente via `ioctl(HIDIOCSFEATURE / HIDIOCGFEATURE)` em `/dev/hidraw*` o protocolo proprietário da MCHOSE (Usage Page `0xFF01`, Report IDs `0x11` e `0x12`, codificação XOR `0xFF` e sincronização por eventos `0xE5`), suportando:
- Receptor 2.4G Wireless 8K (`PID 0x100A`, `0x100B`, `0x1020`)
- Conexão USB Com Fio (`PID 0x4019`)

---

## 📄 Licença

Distribuído sob a licença **MIT**. Veja o arquivo [LICENSE](LICENSE) para mais detalhes.
