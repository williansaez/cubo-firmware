<div align="center">

# Cubo

**Um firmware novo para o GeekMagic Cube-Max: recife vivo em pixel art, avisos do iPhone e a música do Mac.**

<img src="docs/recife.gif" width="360" alt="Peixes em pixel art nadando em volta de um recife, com algas e corais balançando">

[Instalar](#instalar) · [Usar](#usar) · [Mandar avisos](docs/avisos.md) · [Hardware](#hardware) · [English](README.en.md)

</div>

O Cube-Max é um cubo de mesa com uma tela de 240x240 sob um prisma: preto fica transparente, e o que é claro parece flutuar. Este projeto troca todo o programa de fábrica por um feito para isso. Não usa nuvem do fabricante, nem aplicativo no telefone, nem programa no computador.

## O que ele faz

<table>
<tr>
<td width="33%"><img src="docs/aviso.png" alt="Cartão de aviso do WhatsApp"></td>
<td width="33%"><img src="docs/musica.png" alt="Capa, título e artista da música"></td>
<td width="33%"><img src="docs/letra.png" alt="Letra da música sobre a capa escurecida"></td>
</tr>
<tr>
<td><b>Avisos do iPhone</b><br>Chegam por Bluetooth, com filtro de aplicativos e tempo na tela à sua escolha.</td>
<td><b>Música do Mac</b><br>Capa e progresso do que toca no app Música. Os toques pausam e trocam de faixa.</td>
<td><b>Letra sincronizada</b><br>Vem do <a href="https://lrclib.net">LRCLIB</a>, uma linha por vez, no ritmo da música.</td>
</tr>
</table>

E, quando nada acontece, o **recife**. Não é um vídeo: o cubo simula a vida do tanque a cada quadro. Os peixes têm fome, crescem, envelhecem e dão lugar a outros. Um toque no topo joga comida.

Também tem painel web com senha, brilho noturno, duas redes Wi-Fi guardadas, atualização pela rede e uma [porta para avisos de outros projetos](docs/avisos.md).

*As imagens acima saíram do próprio código de desenho do firmware, com dados inventados.*

## Antes de instalar

> [!WARNING]
> Instalar pode inutilizar o cubo. A porta USB dele só fornece energia: se o firmware travar ao iniciar, a recuperação exige abrir o aparelho e usar um adaptador serial de 3,3 V. Não há cópia pública do firmware original.

| | |
|---|---|
| **Testado em** | uma única unidade, que vinha com o firmware `H2-V3.3.51EN` |
| **Outros modelos** | não testados. Confira o chip e os [pinos](#hardware) antes |
| **Configuração por QR code** | ainda não testada num aparelho real |
| **Idioma** | telas e painel só em português |

## Instalar

**1. Prepare o ambiente.** Instale o [ESP-IDF 5.4.2](https://docs.espressif.com/projects/esp-idf/en/v5.4.2/esp32/get-started/) em `~/esp/esp-idf-v5.4.2`, com Python 3.11. O `build.sh` conta com esse caminho.

**2. Escolha a senha.** Ela protege a rede de configuração e é a primeira senha do painel.

```bash
cp main/secret.example.h main/secret.h
```

Edite `main/secret.h` e troque o valor de exemplo por 8 a 63 letras e números.

**3. Gere as fontes e o QR code.** Baixe a [Montserrat](https://fonts.google.com/specimen/Montserrat) e use o arquivo Medium:

```bash
pip install segno Pillow
```

```bash
python3 tools/gen_assets.py Montserrat-Medium.ttf main/secret.h main/assets.h
```

**4. Compile.**

```bash
bash build.sh
```

**5. Envie.** Com o firmware original ligado à sua rede, abra `http://IP-DO-CUBO/update` e escolha `build/sonda.bin`.

**6. Configure o Wi-Fi.** Depois de 20 segundos sem rede, o cubo cria a rede `Cubo` e mostra um QR code. Entre nela com o telefone e escolha o seu Wi-Fi na página que abrir.

O firmware novo só se torna definitivo ao entrar no Wi-Fi. Antes disso, desligar e ligar o cubo volta ao anterior. O original some quando você fizer a primeira atualização.

### Atualizar

Pelo painel, ou por comando:

```bash
curl -u cubo -H "X-Cubo: 1" --data-binary @build/sonda.bin http://IP-DO-CUBO/update
```

## Usar

O topo do cubo é sensível ao toque.

| Toque | No recife | Nos avisos | Na música |
|---|---|---|---|
| **1** | dá comida | volta ao recife | pausa ou continua |
| **2** | abre os avisos | próximo | próxima faixa |
| **3** | mostra a rede | anterior | faixa anterior |
| **Segurar** | liga um iPhone | limpa todos | vai da capa à letra, e dela aos avisos |

**Ligar o iPhone:** segure o topo com o recife na tela. No iPhone, abra Ajustes, Bluetooth, toque em **Cubo**, digite o código e permita os avisos.

**Ligar o Mac:** o cubo aparece no app Música como um controle remoto. Clique em **Cubo** e digite o código mostrado na tela.

**Painel:** abra `http://IP-DO-CUBO` no navegador, na mesma rede.

## Avisos de outros projetos

Qualquer programa na rede local pode escrever na tela:

```bash
printf 'Backup\nTerminou\nTudo salvo' | curl -u cubo -H "X-Cubo: 1" --data-binary @- http://IP-DO-CUBO/notify
```

O formato, os limites e as respostas estão no [contrato de avisos](docs/avisos.md), com um exemplo em Python.

## Hardware

Pinos e valores levantados nesta unidade. O fabricante não os documenta.

| Parte | Detalhe |
|---|---|
| Chip | ESP32 clássico, módulo `GM32-N16`, 16 MB de flash, sem PSRAM em uso |
| Tela | ST7789, 240x240, SPI a 40 MHz, modo 3 |
| Pinos da tela | SCLK 18, MOSI 23, CS 15, DC 2, RST 4 |
| Orientação | `MADCTL 0x48`: espelhada por causa do prisma, com azul primeiro |
| Luz da tela | GPIO 25, acesa em nível baixo |
| Toque | GPIO 16, nível alto enquanto tocado |

A memória é o recurso escasso: Wi-Fi, Bluetooth, servidor web e tela dividem a RAM interna. Por isso a imagem é montada em faixas de 8 linhas, sem guardar o quadro inteiro. O recife roda a cerca de 26 quadros por segundo.

## Onde fica cada coisa

| Arquivo em `main/` | Papel |
|---|---|
| `display.c` | tela, toques e decisão do que mostrar |
| `screens.c`, `text.c` | desenho das telas e do texto |
| `reef/` | o recife e a camada mínima que substitui o LVGL |
| `phone.c`, `notices.c`, `apps.c` | iPhone (ANCS), fila de avisos e filtro |
| `player.c`, `dacp.c`, `png.c` | app Música (DACP) e capa |
| `lyrics.c`, `words.c` | busca da letra e ritmo |
| `net.c`, `web.c`, `guard.c` | Wi-Fi, painel e volta à versão anterior |

## Segurança

- O painel usa HTTP sem criptografia. Mantenha o cubo na rede de casa e não abra a porta dele para a internet.
- `main/secret.h` e `main/assets.h` ficam fora do Git, porque os dois contêm a senha. O segundo a leva dentro do QR code.
- Não publique o seu `sonda.bin`: a senha também está nele.
- A senha do Wi-Fi fica só na memória do cubo, sem criptografia.

## Créditos e licença

O recife vem do [HoloCubic Cyber Aquarium](https://github.com/6xdax/holocubic-cyber-aquarium), de 6xdax. As mudanças estão no topo de [`reef.cpp`](main/reef/reef.cpp). As letras das telas são da fonte Montserrat (SIL Open Font License).

Este projeto é distribuído sob a [GPL-3.0](LICENSE), a mesma licença do recife. Não tem ligação com a GeekMagic nem com a Apple.
