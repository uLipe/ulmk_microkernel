# 01 · The first message without main()

[![Leia esta documentação em Português (Brasil)](../../assets/icons/pt-BR.svg)](../../pt-BR/learn/01-hello.md)

## Who calls the application?

We want to print a sentence and stop the simulator. If we ask it to exit as
soon as we create the printing task, that task might not even have started.
We need to distinguish two events: **creating a thread** and **finishing its
work**.

A thread is a sequence of execution with its own stack and state. After
preparing the machine, the kernel starts the application's first thread, the
root thread. It receives boot information, organizes services and chooses who
will do the work. This is where we start reading the program, even without
`main()`.

![Boot leads to the root thread, the hello task and the console service; completion travels back to root](../../assets/diagrams/01-hello.en.png)

[Draw.io source](../../assets/diagrams/01-hello.en.drawio)

## Experiment: one sentence and a clean exit

From the root of `ulmk`, use the default emulated board `boards/qemu_tc3xx`
(TriCore). The component ships with the repository. Run the second line only
if the first succeeds.

```sh
python3 tools/dev.py build --clean --no-components --component hello_world
python3 tools/dev.py build qemu
echo $?
```

The build produces `../build/ulipe-tricore-qemu_tc3xx/ulmk`. Look for
`ulmk: hello from userspace — hello world!` among the boot messages.
The shell should return on its own and `echo $?` should print `0`. The
sentence shows that we reached the write; returning to the shell without
intervention also tests the exit path. If you have to stop QEMU, the second
part hasn't been demonstrated.

![hello_world running in QEMU and printing the greeting from userspace](../../assets/animations/01-hello.gif)

[Transcript](../../assets/animations/01-hello.txt) · Recorded excerpt with edited pauses.

## Follow the message through the code

Here is the root thread already linked into the image:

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

The task and root share one notification:

<!-- example: components/hello_world/src/hello_world.c#greeting -->
```c
#define HELLO_DONE_BIT	(1u << 0)

static ULMK_PRIVATE ulmk_notif_t g_done;

static void hello_entry(void *arg)
{
	(void)arg;

	board_console_puts("ulmk: hello from userspace — hello world!\n");
	(void)ulmk_notif_signal(g_done, HELLO_DONE_BIT);
	ulmk_thread_exit();
}

void hello_world_wait(void)
{
	uint32_t bits;

	if (g_done != ULMK_NOTIF_INVALID)
		(void)ulmk_notif_wait(g_done, HELLO_DONE_BIT, &bits);
}
```

1. In `components/hello_world/src/root_thread.c`, `ulmk_root_thread(info)`
   calls `board_services_init(info)` before `hello_world_init(info)`.
   The console service is ready when the task needs it.
2. In `components/hello_world/src/hello_world.c`, initialization creates
   notification `g_done` and registers `hello_entry` with priority 10, a
   2048-byte stack and `ULMK_PRIV_USER` privilege. The return value of
   `ulmk_thread_create` identifies the thread, not completion of the print.
3. `hello_entry` requests output over IPC with `board_console_puts`. Only
   then does it signal `HELLO_DONE_BIT` and call `ulmk_thread_exit()`.
   The application doesn't write a board register.
4. With `ULMK_CONFIG_SIM_EXIT`, root waits for that bit in `hello_world_wait()`
   before calling `ulmk_board_sim_exit(0)`. The bit records an event even if
   it's already pending when the wait starts. Exiting one thread and stopping
   the simulator are different operations. The demo assumes successful
   creation and signaling. If the console stays silent, even status 0 isn't
   sufficient: the wait skips an invalid notification.

## Exercise: change machines

**Hypothesis.** Changing the console device preserves the sentence and clean
exit because the component depends on a board service.

**Procedure.** Leave the source unchanged. Select ARMv8-M for both steps:

```sh
python3 tools/dev.py build --board boards/qemu_mps2_an505 --clean --no-components --component hello_world
python3 tools/dev.py build qemu --board boards/qemu_mps2_an505
echo $?
```

**Check.** Compare the sentence and the `0`, not the boot banners. Both
images call `board_console_puts`; the selected board supplies the service.

## Reference

[Root](../../../components/hello_world/src/root_thread.c) ·
[Task and notification](../../../components/hello_world/src/hello_world.c)

Read more in the [user guide](../user-guide/index.md) and
[component specification](../../component_spec.md).
Continue to [02 · Threads and priorities](02-threads.md).
