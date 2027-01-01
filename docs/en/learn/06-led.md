# 06 · From a command to an LED pin

[![Leia esta documentação em Português (Brasil)](../../assets/icons/pt-BR.svg)](../../pt-BR/learn/06-led.md)

## Does writing 1 turn it on?

On the TC275 Lite, LED1 and LED2 are active low. The logical state “on”
requires electrical level **zero**. If every application had to know that
detail, changing boards would mean reviewing all of them. Let's separate
the decision of **when** to switch on, the translation to a pin and the
hardware access.

![The application requests a logical state, the board translates polarity and the GPIO server drives the pin](../../assets/diagrams/06-led.en.png)

[Draw.io source](../../assets/diagrams/06-led.en.drawio)

## Experiment: observe two outputs

TriCore QEMU can't replace the `KIT_AURIX_TC275_LITE` for this experiment.
Without a board, use the recording and follow the code. To build, you'll need
`../ulmk_userspace_drivers/`, `../ulmk_boards/` and the TC27D headers described in
`../ulmk_boards/tc275_lite/deps/README.md`. From the root of `ulmk`:

```sh
BOARD=../ulmk_boards/tc275_lite
ELF=../build/ulipe-tricore-tc275_lite/ulmk
python3 tools/dev.py build --board "$BOARD" --clean --no-components --component board_blinky
```

**Only on a dedicated kit after a successful build:** the next step replaces
the application in PFlash and may stop other OpenOCD sessions. Connect only
the intended kit. Set up OpenOCD and TAS following
`../ulmk_boards/tc275_lite/scripts/README-openocd.md`, start TAS and close
debuggers and serial monitors. In the same build terminal:

```sh
"$BOARD/scripts/flash.sh" "$ELF"
```

Wait for `flash + start — done`. Open the kit's VCOM at 115200 8N1. You may
have missed the `ulmk Microkernel sample: TC275 Lite blinky` banner. Type
`help` and press Enter: look for `cmds: help status led1 on|off led2 on|off`.
With `status`, look for `led1=` and `led2=`. Also check the two LEDs on the
board: the serial banner alone doesn't show that the pins changed.

![board_blinky startup banner on the TC275 Lite serial console](../../assets/animations/06-led.gif)

[Transcript](../../assets/animations/06-led.txt) · Recorded excerpt with edited pauses.

## From root to the GPIO class

The following paths start at `../ulmk_boards/tc275_lite/` unless noted.

1. In `components/board_blinky/src/root_thread.c`, root calls
   `ulmk_device_manager_init(info)` with the `base` profile. In
   `board_services.c`, `gpio_init(0u)` starts the GPIO **class** server
   before LED configuration. The BSP owns that start and the MMIO backend.
2. `board_leds.c` maps LED1 and LED2 to P00.5 and P00.6. `board_leds_set`
   inverts the level for the active-low pins, then calls the board wrapper
   `gpio_set`. That wrapper fills an `ulmk_dev_t` and calls `ulmk_gpio_set`.
3. `ulmk_gpio_set` lives in `ulmk_userspace_drivers/classes/gpio/client.c`.
   It sends `GPIO_MSG_SET` over IPC. The class server in
   `classes/gpio/server.c` handles that opcode on its own thread and asks
   the BSP backend in `drivers/gpio/src/hardware.c` to drive the pin.
   Blinky never executes that backend.

The board `drivers/gpio/src/client.c` only forwards to the typed class.
Look for `GPIO_MSG_SET` in the class, not in the BSP shim.

## Exercise: why doesn't the command stick?

**Hypothesis.** `led1 on` doesn't freeze the animation.

**Procedure.** Send the command and watch several cycles or trace two loop
iterations on paper. Compare `shell_exec`, `g_phase` and `sleep_with_shell`.

**Check.** Each phase writes both states again. The nominal 100 ms wait
splits into two 50 ms waits to service the console. A full cycle takes two
phases, about 200 ms plus the work done by the program.

See the [porting guide](../porting/index.md) and the
[user guide](../user-guide/index.md).
Next: [07 · Interrupts](07-irq.md).
