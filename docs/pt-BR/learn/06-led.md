# 06 · Do comando ao pino de um LED

[![Read this documentation in English](../../assets/icons/en.svg)](../../en/learn/06-led.md)

## Acender é escrever 1?

Na TC275 Lite, LED1 e LED2 são ativos em nível baixo. O valor lógico
“aceso” pede nível elétrico **zero**. Se cada aplicação precisasse conhecer
esse detalhe, trocar de placa exigiria revisar todas elas. Vamos separar a
decisão de **quando** acender, a tradução para um pino e o acesso ao hardware.

![A aplicação pede um estado lógico; a placa traduz a polaridade e o servidor GPIO atua no pino](../../assets/diagrams/06-led.pt-BR.png)

[Fonte Draw.io](../../assets/diagrams/06-led.pt-BR.drawio)

## Experimento: observe duas saídas

O QEMU TriCore não substitui o kit `KIT_AURIX_TC275_LITE` nesta experiência.
Sem placa, use a captura e siga o código. Para compilar, tenha `../ulmk_userspace_drivers/`,
`../ulmk_boards/` e os headers TC27D indicados em
`../ulmk_boards/tc275_lite/deps/README.pt-BR.md`. Na raiz de `ulmk`:

```sh
BOARD=../ulmk_boards/tc275_lite
ELF=../build/ulipe-tricore-tc275_lite/ulmk
python3 tools/dev.py build --board "$BOARD" --clean --no-components --component board_blinky
```

**Só com o kit dedicado e após compilar com sucesso:** a próxima etapa
substitui a aplicação na PFlash e pode encerrar outras sessões OpenOCD.
Conecte apenas o kit correto. Prepare OpenOCD e TAS conforme
`../ulmk_boards/tc275_lite/scripts/README-openocd.pt-BR.md`, inicie o TAS e
feche depuradores e monitores seriais. No mesmo terminal de compilação:

```sh
"$BOARD/scripts/flash.sh" "$ELF"
```

Aguarde `flash + start — done`. Abra a VCOM do kit a 115200 8N1. O anúncio
`ulmk Microkernel sample: TC275 Lite blinky` pode já ter passado. Digite
`help` e pressione Enter: procure `cmds: help status led1 on|off led2 on|off`.
Com `status`, procure `led1=` e `led2=`. Confira também os dois LEDs na
placa: o anúncio serial sozinho não demonstra que os pinos mudaram.

![Anúncio de inicialização do board_blinky na serial da TC275 Lite](../../assets/animations/06-led.gif)

[Transcrição](../../assets/animations/06-led.txt) · Trecho real com pausas editadas.

## Da raiz à classe GPIO

Os caminhos a seguir partem de `../ulmk_boards/tc275_lite/`, salvo indicação
em contrário.

1. Em `components/board_blinky/src/root_thread.c`, a raiz chama
   `ulmk_device_manager_init(info)` com o perfil `base`. Em
   `board_services.c`, `gpio_init(0u)` inicia o servidor da **classe** GPIO
   antes da configuração dos LEDs. O BSP é dono dessa partida e do backend
   de MMIO.
2. `board_leds.c` converte LED1 e LED2 em P00.5 e P00.6. `board_leds_set`
   inverte o nível dos pinos ativos em baixo e chama o invólucro da placa
   `gpio_set`. Esse invólucro preenche um `ulmk_dev_t` e chama
   `ulmk_gpio_set`.
3. `ulmk_gpio_set` vive em `ulmk_userspace_drivers/classes/gpio/client.c`.
   Ele envia `GPIO_MSG_SET` por IPC. O servidor da classe, em
   `classes/gpio/server.c`, trata esse opcode na própria thread e pede ao
   backend do BSP em `drivers/gpio/src/hardware.c` que atue no pino.
   O blinky nunca executa esse backend.

O `drivers/gpio/src/client.c` da placa só encaminha à classe tipada.
Procure `GPIO_MSG_SET` na classe, não no invólucro do BSP.

## Exercício: por que o comando não fica valendo?

**Hipótese.** `led1 on` não congela a animação.

**Roteiro.** Envie o comando e observe alguns ciclos ou simule duas voltas
do laço no papel. Compare `shell_exec`, `g_phase` e `sleep_with_shell`.

**Confira.** A cada fase, o laço reescreve os dois estados. A espera nominal
de 100 ms se divide em duas de 50 ms para atender o console. Um ciclo completo
tem duas fases, cerca de 200 ms mais o trabalho do programa.

Veja o [guia de portabilidade](../porting/index.md) e o
[guia do usuário](../user-guide/index.md).
A seguir: [07 · Interrupções](07-irq.md).
