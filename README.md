# 🔐 KTN Krypto

**Assistente de overclock e undervolt seguro para GPUs.** O KTN Krypto te guia passo a passo no **AMD Adrenalin** e no **MSI Afterburner** para extrair desempenho da sua placa de vídeo sem arriscar a saúde dela.

Feito pela **KTN Dev**. 🚧 *Em desenvolvimento.* Status atual: **M1 – Monitor** (leitura de sensores na RX 580 via ADL, em console).

---

## Por que o KTN Krypto?

- **Seguro por padrão:** o app **nunca escreve na GPU**. Ele só lê sensores (100% user-mode) e gera/guia os ajustes nas ferramentas que você já usa.
- **Modo Longevidade:** nunca passa da tensão de fábrica, respeita tetos térmicos e não mexe em VBIOS.
- **Ganho real, não placebo:** mede se o ajuste realmente melhorou o desempenho antes de recomendar mantê-lo.

## Recursos planejados

- 🩺 **Diagnóstico** da GPU e do sistema
- 🔍 **Raio-X de potencial:** VRAM, núcleo, cooler, VRM e fonte
- 📈 **Detector de ganho real** (FPS / frametime)
- 🔥 **Stress test** em Vulkan
- 🪜 **Assistente de degraus:** sobe/desce clocks e tensões aos poucos
- 🛡️ **Watchdog:** monitora e reverte se algo sair do seguro

## Compatibilidade

| Fase | GPUs | Interface |
|---|---|---|
| MVP | AMD Polaris (RX 580 / 2048SP) | ADL |
| Depois | AMD RDNA | ADLX |
| Futuro | NVIDIA | — |

Integrações: AMD Adrenalin (perfis XML), MSI Afterburner (.cfg), HWiNFO, RTSS e PresentMon.

## Roadmap

1. **M1** Monitor de sensores
2. **M2** Watchdog
3. **M3** Perfis XML do Adrenalin
4. **M4** Stress test
5. **M5** Detector de ganho real + assistente
6. **M6** Raio-X de potencial / Modo Longevidade
7. **M7** Afterburner, ADLX e pós-MVP

## Stack

C++20 · CMake · Windows 10/11 x64 · AMD ADL SDK · nlohmann/json

## Estrutura do código

```
src/
  core/        tipos centrais, IDs PCI, gravação CSV
  backends/    IGpuBackend (somente leitura) + adl/ (Polaris)
  watchdog/    estado anti-travamento (state.json atômico)
  app/         ktn_monitor (M1, console)
tests/         testes unitários (sem dependências)
cmake/         toolchain MinGW para compilação cruzada
```

## Compilar no Windows (Visual Studio 2022)

Requisitos: Visual Studio 2022 (ou mais novo) com "Desenvolvimento para desktop com C++", CMake 3.21+ e Git. As dependências (nlohmann/json e headers do ADL SDK) são baixadas automaticamente.

```powershell
cmake --preset windows-msvc
cmake --build --preset windows-msvc
ctest --preset windows-msvc
```

O executável fica em `build\msvc\Release\ktn_monitor.exe`. O `.exe` pronto fica na aba **[Releases](https://github.com/Hey-Reymond/KTN-Krypto/releases)**: cada tag `v*` publica uma release automaticamente pelo GitHub Actions.

## Usar o monitor

```powershell
ktn_monitor.exe                          # GPU, CPU/RAM/disco, sensores a cada 500 ms + veredito de gargalo
ktn_monitor.exe --samples 20 --report gpu-report.json
ktn_monitor.exe --interval 1000 --csv log.csv
```

Ao terminar, o monitor mostra o **detector de gargalo (v1)**: se o limite está na GPU, na CPU (thread única ou todos os núcleos) ou em nada (limite de FPS/V-Sync), com alertas de VRAM, RAM, paginação, disco e thermal throttling. Rode com o jogo aberto em janela.

O `--report` gera um JSON com tudo o que o driver expôs; é ele que confirma quais sensores funcionam na sua placa. Os dados do app ficam em `%LOCALAPPDATA%\KTN Krypto\` (inclui o `state.json` do watchdog).

### Pontos a validar na GPU real

- Unidades de clock e temperatura da ADL (o código aceita MHz/10 kHz e °C/m°C).
- Potência via `ADL2_Overdrive6_CurrentPower_Get` no Polaris.
- Hotspot, VRM e erros de VRAM não são expostos pela OverdriveN no Polaris; virão do HWiNFO.

---

> ⚠️ Overclock e undervolt sempre envolvem algum risco. Use por sua conta e risco.
