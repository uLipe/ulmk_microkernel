# Your first line from userspace

[![Leia esta documentação em Português (Brasil)](../../assets/icons/pt-BR.svg)](../../pt-BR/getting-started/index.md)

You will build a complete firmware image, start a simulated board and find the
thread that prints the greeting. No physical board or companion repository is
needed.

## 1. Set up your environment

This guide uses Linux on an x86-64 computer. Install **Git**, **Python 3.9
or later** and [Docker Engine](https://docs.docker.com/engine/install/).
On Ubuntu 22.04 or 24.04, for example, `sudo apt install git python3` installs
the first two. For Docker, follow the instructions for your distribution.

Run the commands in this guide in a terminal on your computer, **outside the
container**. Before continuing, check the environment as your regular user:

```bash
git --version
python3 --version
docker info
```

The first two commands print the installed versions. The last should show the
`Server` section without errors. If you see `permission denied`, check your
[Docker access permissions](https://docs.docker.com/engine/install/linux-postinstall/).

## 2. Get ulmk

If you already have the sources, open the `ulmk/` directory that contains
`tools/`. Otherwise, with your SSH key configured on GitHub, run:

```bash
git clone git@github.com:uLipe/ulmk_microkernel.git ulmk
cd ulmk
```

The `dev.py` script sets up the build environment
automatically. The first run needs internet access and may take 20–30 minutes
to build the Docker image. Later runs reuse that image. The container includes
CMake, Ninja, the cross-compilers and the QEMU simulator. You don't need to
install these tools on your computer or start the container yourself.

## 3. Build and run the same target

```bash
python3 tools/dev.py build --board boards/qemu_riscv_virt --clean \
    --no-components --component hello_world
python3 tools/dev.py build qemu --board boards/qemu_riscv_virt
```

The first command builds just the `hello_world` example with the kernel and
virtual board support. When you see `Build OK`, the firmware is at
`../build/ulipe-riscv-qemu_riscv_virt/ulmk` on your computer, outside the
repository. The second command runs that file in QEMU. Check that the
boot banner names `qemu_riscv_virt` under `Board`. Then look for these three
lines among the messages that follow:

```text
ulmk: kernel entry
ulmk: switching to root thread
ulmk: hello from userspace — hello world!
```

![Console replay: boot, handoff to the root thread and userspace greeting](../../assets/animations/first-run.gif)

[Plain text](../../assets/animations/first-run.txt) · Shortened replay, not a timing trace.

## 4. Prove which thread printed it

The root thread starts the board services and launches the greeting thread.
On this board `ULMK_CONFIG_SIM_EXIT` is enabled:

<!-- example: components/hello_world/src/root_thread.c#boot-hello -->
```c
void ulmk_root_thread(const ulmk_boot_info_t *info)
{
	board_services_init(info);
	hello_world_init(info);
#if ULMK_CONFIG_SIM_EXIT
	hello_world_wait();
	ulmk_board_sim_exit(0);
#endif
	ulmk_thread_exit();
}
```

Root waits for completion before stopping the simulator with status 0.
The greeting comes from `hello_entry`, which signals completion **after**
the console call. In `components/hello_world/src/hello_world.c`, replace
`hello world!` in `board_console_puts()` with your name. Repeat **both commands
from step 3**: `build qemu` alone reuses the previous executable. Of the
three lines above, only the last should change.

## If you see something else

- **Docker cannot connect:** check `docker info` on the host before changing the firmware.
- **No greeting:** check that the build succeeded and that both commands used the same board. A kernel-only image has no greeting.
- **The simulator never exits:** that is not expected for this example. Stop it with Ctrl+C and check the last line against the three milestones above.

Continue with [the practical lessons](../learn/index.md) or [build your own component](../user-guide/index.md).
To switch boards or understand how the firmware is built, see the
[build system guide](../../build_system_spec.md).

## Reference

- Build: [dev.py](../../../tools/dev.py)
- Userspace: [hello_world.c](../../../components/hello_world/src/hello_world.c) · [root_thread.c](../../../components/hello_world/src/root_thread.c)

---

[ulmk](../../../README.md) · [Reference](../reference/index.md) · [Glossary](../glossary/index.md)
