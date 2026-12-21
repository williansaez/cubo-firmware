# Cubo

Firmware próprio para o GeekMagic Cube-Max (ESP32 clássico, 16 MB de flash, tela ST7789 de 240x240 sob um prisma).

![Recife pixel art](docs/recife.png)

## O que faz

- **Repouso:** um recife em pixel art simulado ao vivo. Os peixes comem, crescem e são substituídos.
- **Avisos do iPhone:** por Bluetooth LE (ANCS), sem aplicativo no telefone.
- **Música do Mac:** o cubo se apresenta ao app Música como controle remoto e mostra capa e letra sincronizada (LRCLIB).
- **Painel web:** Wi-Fi, brilho, horário noturno, filtro de apps e atualização pela rede, com senha.

## Toques no topo

| Toque | No aquário | Nos avisos | Na música |
|---|---|---|---|
| 1 | dá comida | volta ao aquário | pausa |
| 2 | abre os avisos | avança | avança |
| 3 | abre a rede | volta | volta |
| segurar | liga um iPhone | limpa os avisos | letra, depois avisos |

## Compilar

Precisa do ESP-IDF 5.4.2 em `~/esp/esp-idf-v5.4.2`, com o ambiente Python 3.11. O `build.sh` usa esses caminhos.

1. Copie `main/secret.example.h` para `main/secret.h` e escolha a sua senha.
2. Gere as fontes e o QR code. Precisa de `segno`, `Pillow` e da fonte Montserrat Medium:

   ```bash
   python3 tools/gen_assets.py Montserrat-Medium.ttf main/secret.h main/assets.h
   ```

3. Compile:

   ```bash
   bash build.sh
   ```

`main/secret.h` e `main/assets.h` ficam fora do repositório: os dois contêm a senha (o segundo, dentro do QR code).

## Atualizar pela rede

Com este firmware já no cubo:

```bash
curl -u cubo -H "X-Cubo: 1" --data-binary @build/sonda.bin http://IP-DO-CUBO/update
```

Se a versão nova não conseguir entrar no Wi-Fi, o cubo volta à anterior.

A comunicação é HTTP sem criptografia. Use só na rede de casa.

## Licença

GPL-3.0, em [LICENSE](LICENSE). O recife vem do [HoloCubic Cyber Aquarium](https://github.com/6xdax/holocubic-cyber-aquarium), também GPL-3.0; as mudanças estão descritas no topo de `main/reef/reef.cpp`. A fonte Montserrat usa a SIL Open Font License.
