# Avisos para o Cubo, v1

Contrato para qualquer projeto mandar um aviso à tela do cubo pela rede local.

## Pedido

```http
POST /notify HTTP/1.1
Host: 192.168.1.50
Authorization: Basic base64("cubo:" + senha)
X-Cubo: 1

Daemon
Hora da pausa
Você está há 50 minutos sem levantar.
```

O corpo é texto puro em UTF-8, com `\n` entre os campos, nesta ordem:

| Linha | Campo | Limite em bytes |
|---|---|---|
| 1 | aplicativo | 27 |
| 2 | título | 63 |
| 3 em diante | texto | 239 |

- O corpo inteiro tem no máximo 399 bytes. Acima disso o cubo recusa.
- As três linhas são obrigatórias. O texto pode ser vazio, mas a segunda quebra de linha tem que existir.
- Um campo acima do seu limite é cortado sem erro. Letra acentuada conta 2 bytes.
- Emoji some. Quebra de linha dentro do texto vira espaço.
- Aplicativo e título não podem conter `\n`: troque por espaço antes de montar o corpo.
- A cor do ícone sai do nome do aplicativo, e a letra é a primeira do nome. Use sempre o mesmo nome.

## Resposta

| Código | Significado | O que fazer |
|---|---|---|
| 200 `ok` | aceito e na fila da tela | nada |
| 400 | faltam linhas, ou corpo grande demais | corrigir; não repetir |
| 401 | senha errada, ou bloqueio | conferir a senha; não repetir em laço |
| 403 | falta o cabeçalho `X-Cubo` | corrigir; não repetir |
| sem resposta | cubo desligado ou fora da rede | descartar o aviso |

Cinco senhas erradas bloqueiam o acesso por 30 segundos.

## Comportamento

- O aviso novo aparece na hora, por cima do que estiver na tela, pelo tempo escolhido no painel.
- O cubo guarda os 8 últimos, misturados com os do iPhone. Reiniciar apaga todos.
- Cada envio é um aviso novo. Não dá para atualizar nem retirar um aviso enviado.
- O filtro de aplicativos do painel só vale para o iPhone.
- `ok` quer dizer que o cubo aceitou, não que alguém leu.

## Regras para quem envia

1. Endereço e senha vêm de configuração (`CUBO_HOST`, `CUBO_KEY`), nunca do código nem do repositório.
2. Tempo limite de 3 segundos, fora do caminho principal. O cubo desligado não pode travar o projeto.
3. No máximo uma nova tentativa, e só quando não houve resposta. O aviso pode então aparecer duas vezes.
4. Mande só o que merece interromper alguém. Agrupe avisos seguidos em um só.
5. Nada de senhas, códigos ou dados sensíveis: a rede é HTTP sem criptografia, e a tela fica à vista.

A senha é a mesma do painel e também permite trocar o firmware. Só a entregue a projetos seus.

## Exemplo

```python
import base64, os, urllib.request

def avisar(app, titulo, texto=""):
    linha = lambda s: " ".join(s.split())
    cortar = lambda s, n: s.encode()[:n].decode(errors="ignore")
    corpo = "\n".join([cortar(linha(app), 27), cortar(linha(titulo), 63), cortar(linha(texto), 239)])
    senha = base64.b64encode(f"cubo:{os.environ['CUBO_KEY']}".encode()).decode()
    pedido = urllib.request.Request(f"http://{os.environ['CUBO_HOST']}/notify", corpo.encode(),
                                    {"Authorization": f"Basic {senha}", "X-Cubo": "1"})
    try:
        return urllib.request.urlopen(pedido, timeout=3).status == 200
    except OSError:
        return False
```
