# 🔐 KTN Krypto

**Assistente de overclock e undervolt seguro para GPUs.** O KTN Krypto te guia passo a passo no **AMD Adrenalin** e no **MSI Afterburner** para extrair desempenho da sua placa de vídeo sem arriscar a saúde dela.

Feito pela **KTN Dev**. 🚧 *Em desenvolvimento.*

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

C++ · Windows

---

> ⚠️ Overclock e undervolt sempre envolvem algum risco. Use por sua conta e risco.
