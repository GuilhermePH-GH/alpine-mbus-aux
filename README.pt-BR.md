# Adaptador AUX e Bluetooth para Alpine M-Bus (ATtiny85)

*[English version](README.md)*

[![Alpine TDM-7531 em modo CD, mostrando disco 1, faixa 01, com o ATtiny85 no papel do changer](docs/images/display.jpg)](https://youtu.be/n1nK0zFKLmA)

*Clique na foto para ver o vídeo de demonstração.*

Acrescenta uma entrada auxiliar a toca-fitas e rádios Alpine antigos que têm conector de CD-changer M-Bus (DIN redondo de 8 pinos). Um ATtiny85 finge ser o CD-changer, e o rádio entra em CD e libera a entrada de áudio. Um firmware opcional também transforma os botões do próprio rádio em próxima, anterior e play/pause para uma placa de áudio Bluetooth.

Nada é modificado dentro do rádio. Todos os componentes são THT.

## Situação

| Função | Situação no Alpine TDM-7531 |
|---|---|
| Rádio detecta o "changer"; visor mostra disco e faixa, e o tempo enquanto avanço ou retrocesso estiver segurado | Funciona |
| Áudio estéreo pela entrada do changer | Funciona, sem ruído audível |
| Próxima, anterior, pausa, play, troca de fonte, botões de disco 1 a 6 | Funciona |
| Indicadores REPEAT e M.I.X. no visor | Funcionam |
| Avanço e retrocesso rápidos | O comando é confirmado ao rádio, mas não há saída Bluetooth para ele |
| Confirmação de REPEAT e M.I.X., próxima e anterior em M.I.X. | Funciona. O rádio envia cada comando de modo duas vezes, sem prejuízo |
| Saídas de controle do Bluetooth | Funcionam com LEDs; falta testar com uma placa Bluetooth |
| Alimentação para o carro | Ainda não testada em um carro |

Se testar em outro aparelho, abra uma issue com o modelo e um registro do [monitor do barramento](#monitor-do-barramento).

**Aparelhos Ai-NET não são compatíveis.** Eles usam outro protocolo.

## Como funciona

O rádio só libera a entrada do changer se alguém responder no barramento como um changer. O ATtiny85 responde ao ping do rádio, confirma os comandos e informa "tocando" a cada 500 ms. O áudio não passa pelo ATtiny85: vai direto ao conector DIN.

## Esquema

![Esquema](hardware/schematic.png)

| Pino do DIN | Função |
|---|---|
| 1 | BUS |
| 2 | Terra de áudio |
| 3 | Terra do BUS |
| 4 | Direito |
| 5 | Esquerdo |
| 6 | +12 V da bateria |
| 7 | ACC |
| 8 | GND |

Esta pinagem foi conferida no manual de serviço do TDM-7531R e funciona no TDM-7531. Confira a do seu aparelho com o multímetro antes de ligar qualquer coisa.

### Protótipo em protoboard

![Protoboard com o ATtiny85, dois transistores e três LEDs de teste](docs/images/breadboard.jpg)

Versão com o firmware Bluetooth e três LEDs no lugar dos optoacopladores.

### Observações

- **O barramento repousa em cerca de 12 V.** Nunca o ligue direto a um pino de microcontrolador.
- **Mantenha o terra de áudio (pino 2) separado do GND** no adaptador. A entrada do rádio é diferencial e usa o pino 2 como referência.
- Os dois resistores de 10k nas linhas de áudio deixam a entrada quieta quando nada está ligado.
- Um seno de 1 kHz com 0,6 Vpp soa no nível do rádio no TDM-7531 (comparação de ouvido).
- O 78L05 serve só para o ATtiny85. A placa Bluetooth precisa de um regulador próprio.

### Componentes

| Qtd. | Componente | Uso |
|---|---|---|
| 1 | ATtiny85 (DIP-8) | Controlador |
| 2 | BC337 | Q1, Q2 |
| 1 | Resistor 150k | Base de Q2 |
| 1 | Resistor 4k7 | Base de Q1 |
| 5 | Resistor 10k | Base de Q1, coletor de Q2, RESET, áudio (2) |
| 2 | Capacitor 100 nF | ATtiny85, saída do 78L05 |
| 1 | 78L05 | Alimentação de 5 V |
| 1 | 1N4007 | Proteção contra inversão |
| 1 | Resistor 47 ohms 1 W | Proteção contra transientes |
| 1 | Zener 24 V 1 W | Proteção contra transientes |
| 1 | Capacitor 100 uF 35 V | Filtro da alimentação |
| 3 | PC817 e resistor 1k | Só no firmware Bluetooth |

## Firmware

| Pasta | Uso |
|---|---|
| `firmware/alpine_aux_attiny85` | Só a entrada AUX. PB4 aciona um LED de "CD tocando" (1k em série). |
| `firmware/alpine_bt_attiny85` | Entrada AUX e saídas para os botões do Bluetooth. |

1. Instale o [ATTinyCore](https://github.com/SpenceKonde/ATTinyCore) na IDE do Arduino.
2. Abra o `.ino` e escolha ATtiny85 sem bootloader, clock interno de 8 MHz.
3. Grave com um programador ISP, ou use *Sketch > Exportar binário compilado* e grave o `.hex` com um programador como o TL866 (formato Intel HEX).

Os fuses de fábrica servem: low `0x62`, high `0xDF`, extended `0xFF`. O próprio código passa o clock para 8 MHz. Desconecte o M-Bus antes de gravar no circuito.

Se um bit no barramento não ficar perto de 3,0 ms, ajuste o `OSCCAL_TRIM` no código.

### Saídas do Bluetooth

Cada saída dá um pulso alto de 100 ms, para um PC817 ligado no lugar do botão correspondente da placa Bluetooth.

| No rádio | Saída |
|---|---|
| Próxima | NEXT |
| Anterior, um clique | PREV (volta ao início da música na maioria dos celulares) |
| Anterior, dois cliques | PREV duas vezes (música anterior) |
| Pausa ou play | PLAY |
| Sair do CD ou desligar | PLAY (pausa o celular) |
| Voltar ao CD | PLAY (continua) |

PLAY é um botão que alterna, e o ATtiny85 não sabe o que o celular está fazendo. Se os dois ficarem trocados, aperte play ou pausa no celular.

## Monitor do barramento

`tools/mbus_monitor_uno` transforma um Arduino Uno em um monitor de M-Bus que só escuta. Ele decodifica os dois lados da conversa e confere todos os checksums. Ligue o pino digital 2 ao nó RX do esquema (coletor de Q2) e una os GNDs. Abra o Monitor Serial em 115200 baud e envie `p` para ver também a largura dos pulsos.

```
76474.9 ms  RADIO    18A               OK  ping
76513.4 ms  CHANGER  982               OK  resposta ao ping
77968.9 ms  RADIO    111819            OK  retomar
78045.2 ms  CHANGER  9B910100001B      OK  trocando disco ou faixa
78191.0 ms  RADIO    111011            OK  play
78267.3 ms  CHANGER  9F000018          OK  confirmacao
78366.0 ms  CHANGER  9940101000000016  OK  tocando faixa 01 00:00
```

![Bancada com o rádio, o monitor com Arduino Uno, a protoboard e um alto-falante de teste](docs/images/bench.jpg)

Há uma captura mais longa em [`docs/tdm-7531-log.txt`](docs/tdm-7531-log.txt).

## Resumo do protocolo

Um fio só, com pull-up do rádio para a tensão da bateria. Qualquer um dos lados o puxa para o GND. Cada bit dura 3 ms.

| Bit | Tempo em nível baixo (nominal) | Medido no TDM-7531 |
|---|---|---|
| 0 | 0,6 ms | 0,624 a 0,632 ms |
| 1 | 1,8 ms | 1,824 a 1,836 ms |

Os quadros são formados por dígitos de 4 bits, com o bit mais significativo primeiro. O primeiro dígito indica quem envia (1 = rádio, 9 = changer). O último é o checksum: XOR de todos os anteriores, mais 1, mantendo os 4 bits baixos.

| Quadro (sem checksum) | Significado |
|---|---|
| `18` / `98` | Ping / resposta. Sem resposta, o rádio repete o ping a cada 2 s |
| `19` | Pedido de status |
| `11101` / `11102` | Play / pausa |
| `11140` | Parar (troca de fonte ou desligamento) |
| `11181` | Retomar |
| `113dttff` | Selecionar disco `d` (0 = atual), faixa `tt` |
| `11109` / `11105` | Avanço / retrocesso rápido (botão segurado). Ao soltar, vem `11101` |
| `114rm000` | Modos: `r` = 0 desligado, 4 repeat, 8 repeat all; `m` = 0 desligado, 2 M.I.X., 8 scan |
| `1130A314` / `1130B314` | Próxima / anterior em M.I.X. (do projeto original) |
| `9F.....` | Confirmação |
| `9B9dtt.....` | Trocando disco ou faixa |
| `994` / `993` / `992` + `tt01mmssrm0.` | Tocando / pausado / parado, com faixa, tempo e modos. O rádio repete o `114` até ver os modos aqui. O TDM-7531 só mostra o tempo durante avanço e retrocesso rápidos |

## Créditos

- **Harald W. Leschner (DK6YF)**: [atmega128_alpine-mbus-emulator](https://github.com/picohari/atmega128_alpine-mbus-emulator). O protocolo, as sequências de resposta e a interface com dois transistores vêm do trabalho dele.
- [hohensohn.info/mbus](http://www.hohensohn.info/mbus/), a referência do protocolo citada naquele projeto.
- **Guilherme Paolozzi Hernandes (GH)**: adaptação para o ATtiny85, hardware, medições e testes no TDM-7531.
- Firmware e documentação escritos com a ajuda do Claude (Anthropic).

### Mudanças em relação ao projeto original

- Usa um ATtiny85 com oscilador interno, no lugar de um ATmega128 com cristal.
- LCD, UART e EEPROM removidos.
- Recepção e transmissão usam um único timer de 100 µs, com detecção de colisão e reenvio.
- Novas saídas para controle do Bluetooth.
- Novo monitor de barramento para Arduino Uno.

## Licença

GPL-3.0. Veja [LICENSE](LICENSE). Sem garantia: a ligação ao seu rádio e ao seu carro é por sua conta e risco.

Alpine é marca do seu proprietário. Este projeto não tem ligação com a Alpine.
