# Device manager test fixtures: display and input

[![Leia esta documentação em Português (Brasil)](../../docs/assets/icons/pt-BR.svg)](README.pt-BR.md)

<!-- doc:reference -->

The display and pointer fixtures exercise the optional generic protocol.
They are not the PURE SCREEN and INPUT contracts. The manager and public
headers live in `../ulmk_userspace_drivers/`, relative to `ulmk/`.

## Which headers does a build use?

Both [the unit Makefile](../device_manager_unit/Makefile) and
[the SDK case](../sdk_suite/device_manager/Makefile) use `$(DRIVERS)/include`
and sources from `$(DRIVERS)/manager`. `DRIVERS` points to the sibling
checkout by default. The shared SDK need not package the component.

## What must stay in sync?

| Header | Contract exercised by the test doubles |
|---|---|
| [Display](include/ulmk_device_display.h) | `/dev/dispN`, class 1. `INFO` returns width, height, bits per pixel, byte stride and framebuffer count. `GET_FB` selects a buffer; `ON` controls power. A present write carries a header and optional dirty rectangles. If the list exceeds the inline limit, the helper requests a full frame (`n_rects = 0`). |
| [Input](include/ulmk_device_input.h) | `/dev/inputN`, class 2. A nonblocking read returns an 8-byte event (`x`, `y`, state, padding), zero when idle or a negative error. Released is 0 and pressed is 1. |

Check structure layouts and request numbers against the [unit doubles](../device_manager_unit/protocol_dummy.c)
and [QEMU servers](../sdk_suite/device_manager/root_thread.c). Do not
interpret the pointer fixture as a stream of typed input events.

[Device manager](../../docs/device_manager_spec.md) ·
[Components](../../docs/component_spec.md) ·
[Reference index](../../docs/en/reference/index.md)
