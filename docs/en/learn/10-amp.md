# 10 · AMP: a call between two firmware images

[![Leia esta documentação em Português (Brasil)](../../assets/icons/pt-BR.svg)](../../pt-BR/learn/10-amp.md)

## What if each CPU has its own kernel?

We want to reuse the client of an echo service, but the server now lives in
another image. In SMP, two threads can use an endpoint in the same kernel.
In asymmetric multiprocessing (AMP), each image manages its own objects.
A local endpoint handle doesn't identify a service in the other kernel.

A local intermediary, the **proxy**, receives the request over IPC. Service
and request identifiers travel between images along with the message data.
A shared region carries the data; an interrupt alerts the other side. On the
way back, the request identifier lets the proxy match a reply to the right
request.

![From client to proxy over local IPC, across shared memory to the second image and back](../../assets/diagrams/10-amp.en.png)

[Draw.io source](../../assets/diagrams/10-amp.en.drawio)

## Experiment: two images in one QEMU machine

Use the sibling repository `ulmk_assymetric` (spelled that way) and the
Docker image prepared in [lesson 01](01-hello.md). Start at the root of
`ulmk` on the host. The subshell changes directories only for this experiment.
Both trees are read-only. The build stays in the container. Use a kernel
checkout with `HAVE_IN_PLACE_DATA` support.

```sh
(
  cd ../ulmk_assymetric || exit 1
  docker run --rm --user "$(id -u):$(id -g)" \
    -v "$PWD:/amp:ro" -v "$PWD/../ulmk:/workspace:ro" \
    -w /amp ulipe-microkernel:dev bash -ec '
      cmake -S tests/qemu -B /tmp/amp-qemu -G Ninja
      cmake --build /tmp/amp-qemu
      ctest --test-dir /tmp/amp-qemu -V -R "^dual_ulmk$"
    '
)
```

Look for `DUAL_ULMK: QEMU local calls=128` and `DUAL_ULMK: QEMU remote calls=128`,
each with its own `elapsed_us=`, followed by `DUAL_ULMK: PASS`. The command
should exit with status 0. There's no fixed time to reproduce.

![Local and remote echo calls in RISC-V QEMU](../../assets/animations/10-amp.gif)

[Transcript](../../assets/animations/10-amp.txt) · Earlier build commands; compare the guest output.

## Where does local IPC end?

The following paths start at `../ulmk_assymetric/`.

1. `tests/qemu/CMakeLists.txt` defines a test that starts `host.elf` on
   hart 0 and loads `remote_ulmk.elf` on hart 1. `-smp 2` provides two
   harts to QEMU; it doesn't require them to share a scheduler.
2. In `tests/qemu/boards/host/host.c`, `echo_call` selects `ulmk_ep_call`
   for the local service or `amp_ulmk_call` for the imported one. `benchmark`
   checks the transport return code, service status and contents of each
   echo. Counting replies without comparing data wouldn't be enough.
3. In `tests/qemu/boards/remote_ulmk/remote.c`, `adapter` calls
   `echo_server` through an endpoint **in the second image**. Only the
   adapter waits for the service; the transport thread keeps managing the link.

## Exercise: replace the server

**Hypothesis.** The same client can receive an echo from bare-metal firmware.

**Procedure.** Repeat the block replacing `^dual_ulmk$` with `^hello_remote$`.
Compare the ELF passed to `-device loader` in the two verbose CTest logs.
The second run loads `hello_remote1.elf` from `tests/qemu/baremetal/` sources.

**Check.** The host stays the same; the ELF on hart 1 changes. Look for
both counts of 128 and `DUAL_ULMK: PASS`. If you see `rc=-5`, first check
whether the remote image was loaded on the right hart. The report name
comes from the host; it doesn't identify which firmware replied.

For a simpler one-word call outside ulmk, compare `samples/hello_remote/host/hello.c`
with `samples/hello_remote/remote/echo.c` in the AMP tree. `samples/remote_service/`
shows how Zephyr keeps sampling across two sessions in a single simulator image.

Read `../ulmk_assymetric/docs/ipc_spec.md` and compare the
[SMP specification](../../smp_spec.md) with the [local API](../../api_spec.md).
Next: [11 · Execution time](11-timing.md).
