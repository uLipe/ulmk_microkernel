# Device manager test fixtures: display and input

[![Leia esta documentação em Português (Brasil)](../../docs/assets/icons/pt-BR.svg)](README.pt-BR.md)

These two headers let kernel CI exercise device classes without checking out
`ulmk_apps`. They are test copies, not the source of the class definitions.
The generic registry and IPC protocol belong to
[`ulmk_device_manager`](../../components/ulmk_device_manager/include/ulmk_device.h).
Class policy lives in `ulmk_apps/ulmk_device_classes/include/`.

## Which headers does a build use?

Both [the unit Makefile](../device_manager_unit/Makefile) and
[the SDK case](../sdk_suite/device_manager/Makefile) select **one directory**,
in this order:

1. `../ulmk_apps/ulmk_device_classes/include` relative to the kernel repository.
2. `/ulmk_apps/ulmk_device_classes/include` on the container mount.
3. [The local copies](include/) if neither directory exists.

Selection is by directory, not by file. A partial apps checkout can hide both
copies. If local results differ from CI, check the compiler's `-I` path first.

## What must stay in sync?

| Header | Contract exercised by the test doubles |
|---|---|
| [Display](include/ulmk_device_display.h) | `/dev/dispN`, class 1. `INFO` returns width, height, bits per pixel, byte stride and framebuffer count. `GET_FB` selects a buffer; `ON` controls power. A present write carries a header and optional dirty rectangles. If the list exceeds the inline limit, the helper requests a full frame (`n_rects = 0`). |
| [Input](include/ulmk_device_input.h) | `/dev/inputN`, class 2. A nonblocking read returns an 8-byte event (`x`, `y`, state, padding), zero when idle or a negative error. Released is 0 and pressed is 1. |

When class policy changes, compare both headers with the same filenames in
the apps directory, including structure layout, request numbers and inline
helpers. Review the [unit doubles](../device_manager_unit/protocol_dummy.c)
and [QEMU servers](../sdk_suite/device_manager/root_thread.c) together. The
SDK case compiles `registry.c` and `client.c` directly even though the SDK
also ships a device manager archive.

[Device manager](../../docs/device_manager_spec.md) ·
[Components](../../docs/component_spec.md) ·
[Reference index](../../docs/en/reference/index.md)
