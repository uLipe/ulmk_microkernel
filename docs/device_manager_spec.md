# Device manager: discovery, PURE clients and custom servers

[![Leia esta documentação em Português (Brasil)](assets/icons/pt-BR.svg)](device_manager_spec.pt-BR.md)

<!-- doc:reference -->

[Reference](en/reference/index.md) · [Application manual](application_development_guide.md) · [Public C API](api_spec.md)

Use `<ulmk_device.h>` to open a device by name. A path such as `/dev/can0`
identifies a logical device in this image, not a file or a kernel descriptor.
For a PURE device, opening the path is a local lookup. The typed client
sends operations directly to the controller's server.

## 1. Roles

| Participant | Responsibility |
|---|---|
| `../ulmk_userspace_drivers/` | One external component. `manager/` owns discovery; `include/ulmk_device.h` declares the API. The manager is required by the component, not by the kernel. |
| BSP | Describes devices in the DTS and supplies the hardware bindings and backends. One server per controller owns hardware access. |
| Application | Selects an image profile, starts the manager from root and opens a separate reference per consumer. |

## 2. Runtime model

```c
int ulmk_device_manager_init(const ulmk_boot_info_t *info);
int ulmk_device_open(const char *path, ulmk_dev_t *dev);
int ulmk_device_close(ulmk_dev_t *dev);
```

1. Call `ulmk_device_manager_init(info)` once from the root thread. Check
   for `ULMK_OK` before starting consumers. The root starts the selected
   services in dependency order. Do not also start those controllers by hand.
2. The registry is static after initialization. Each consumer declares its
   own `ulmk_dev_t dev` and checks `ulmk_device_open(path, &dev)` before use.
   Opening a PURE device requires no IPC, starts no hardware and grants no
   additional permissions.
3. Use the matching class header. The typed client talks to the real endpoint
   in `dev`, without a manager or adapter forwarding the request. Check the
   operation result separately from the result of opening the path.
4. Check `ulmk_device_close(&dev)` when done. Never send generic `OPEN` or
   `CLOSE` to PURE endpoints: the same numbers can mean hardware operations
   in their protocols.

`manager/bootstrap.c` publishes the registry after mandatory services
start. Do not retry a partial startup. Opening an unavailable path returns
`ULMK_ESRCH`. For a custom node marked `ulmk,custom`, the same open and
close API sends the generic `OPEN` and `CLOSE` requests to the device.
The generic data and control operations do not apply to PURE handles.

## 3. Optional generic protocol for custom servers

### Types

The public header `include/ulmk_device.h` in `ulmk_userspace_drivers`
defines `ulmk_dev_t`: `ep`, `server`, `class` (`uint16_t`), `instance` and
`flags` (`uint8_t`), `grant_addr` and `grant_size`. The last two cache a
transfer range. Keep a separate handle per client, serialize its use and
do not copy an open handle or edit the cache. `ULMK_DEV_CLASS_NONE` is 0;
`ULMK_DEV_CLASS_ECHO` (0xFE) is for tests.

### Dynamic registration (compatibility only)

The following calls belong to the legacy custom-server protocol. They
are not part of the static bootstrap above. `ulmk_open` performs a registry
lookup by IPC and sends `OPEN` to the returned endpoint. `ulmk_close`
sends `CLOSE`. Unregistering a path does not close existing references.

```c
int ulmk_dev_manager_init(void);
int ulmk_dev_register(const char *path, ulmk_ep_t ep, ulmk_tid_t server,
		      uint16_t class, uint8_t instance);
int ulmk_dev_unregister(const char *path);
```

Initialize once from root. A ready manager returns `ULMK_OK` again;
allocation failure returns `ULMK_ENOMEM`. If thread creation fails, the
manager releases its endpoint and clears the handle so root can retry.
If cleanup itself fails, initialization returns that error.
Supply the **server's actual TID**: it is the target for memory grants.

The dynamic registry in `manager/registry.c` holds
`ULMK_DEV_MAX` (16) entries. Names are exact byte strings starting with `/`,
**2–19 bytes before NUL**, counting the slash. The terminator must fit in
the 20-byte message window even though `ULMK_DEV_PATH_MAX` reserves 21 bytes.
There is no normalization. Invalid paths, duplicate names and invalid
endpoints return `ULMK_EINVAL`; a full table returns `ULMK_ENOSPC`.
An absent name on lookup or removal returns `ULMK_ESRCH`.

Serialize registration: the client sends `PATH` with the name inline, then
`REGISTER` with the four attributes. The manager has one pending path and
checks the sender. Another registration between the two calls can displace it.
Only the matching sender consumes the path, even if insertion fails.

Registry labels are local to the manager endpoint. Replies have label zero
and a signed status in `words[0]`. The name uses the same low-byte-first
encoding as inline device data.

| Registry label | Request | Successful reply after status |
|---|---|---|
| `PATH` (4) | Name in `words[1..5]` | — |
| `REGISTER` (1) | Endpoint, TID, class, instance in `words[0..3]` | — |
| `LOOKUP` (3) | Name in `words[1..5]` | Endpoint, TID, class, instance in `words[1..4]` |
| `UNREGISTER` (2) | Name in `words[1..5]` | — |

### Client

```c
int ulmk_open(const char *path, ulmk_dev_t *dev);
int ulmk_close(ulmk_dev_t *dev);
int ulmk_read(ulmk_dev_t *dev, void *buf, size_t len);
int ulmk_write(ulmk_dev_t *dev, const void *buf, size_t len);
int ulmk_ioctl(ulmk_dev_t *dev, uint32_t req, uint32_t *args, uint32_t nargs);
int ulmk_dev_info(ulmk_dev_t *dev, uint32_t *out, uint32_t nout);
int ulmk_dev_submit(ulmk_dev_t *dev, const void *buf, size_t len);
int ulmk_dev_wait(ulmk_dev_t *dev, void *buf, size_t len);
```

Check for negative [errors](api_spec.md#3-error-codes) before interpreting
the result. An IPC failure is returned directly. On successful transport:

| Operation | Result and units |
|---|---|
| `open`, `close` | `ULMK_OK` on success. Close invalidates the local handle even if the server call fails. A second close returns `ULMK_EINVAL`. |
| `read`, `wait` | Number of bytes received, possibly short. The count occupies 16 bits; split larger reads. |
| `write`, `submit` | Adapter result, not necessarily a byte count. The echo example returns `ULMK_OK` on write. |
| `dev_info` | `ULMK_OK` and up to five `uint32_t` values. Supply `out` and a positive word count. |
| `ioctl` | First reply word as `int`. At most five input/output words; include room for the status in `args[0]`. |

With an open handle, zero-length `read` and `write` return 0 without IPC.
For `submit` and `wait`, `(NULL, 0)` sends an actual request without data.
For compatibility `wait` also treats a null buffer with a nonzero length as
a bufferless request. Use `(NULL, 0)` to express that intent.

For example, after registering the [SDK echo device](../tests/sdk_suite/device_manager/root_thread.c),
its ping ioctl returns a value in the second word:

```c
#include <ulmk_device.h>

static int echo_ping(void)
{
	ulmk_dev_t dev;
	uint32_t args[2] = { 0 };
	int rc;
	int close_rc;

	rc = ulmk_open("/dev/echo0", &dev);
	if (rc != ULMK_OK) {
		return rc;
	}
	rc = ulmk_ioctl(&dev, ULMK_DEV_REQ_IOCTL + 1u, args, 2u);
	close_rc = ulmk_close(&dev);
	if (rc != ULMK_OK) {
		return rc;
	}
	return args[1] == 0xA5A5u ? close_rc : ULMK_EINVAL;
}
```

### Server loop

```c
void ulmk_dev_serve(ulmk_ep_t ep, const struct ulmk_dev_ops *ops, void *ctx);
```

With valid `ep` and `ops`, the server loop in `manager/serve.c`
receives, calls one callback with `ctx` first, then replies. Missing callbacks
return `ULMK_ENOTSUP`, including `open` and `close`. Implement both even
if they only return success. `read` and `write` also receive a `flags` word
(`ULMK_DEV_F_INLINE` or zero); `submit` and `wait` do not. Never retain a
pointer to the loop's temporary inline buffer after returning.

Both the registry and the adapter keep `recv`/`reply` in their transport
loops. Dispatch reuses the received message for the reply; only `ioctl`
preserves the input words for in-place updates. The adapter must return
the number of bytes actually produced by `read` or `wait`, at most `len`.

### Message layout

`ULMK_DEV_REQ_` labels are `OPEN` 1, `CLOSE` 2, `READ` 3, `WRITE` 4,
`INFO` 5, `SUBMIT` 6 and `WAIT` 7. For the four buffer operations:

| Transfer | Request | Successful reply |
|---|---|---|
| 1–20 bytes (`ULMK_DEV_INLINE_BYTES`) | Set `ULMK_DEV_REQ_F_INLINE` in `label`; `words[0]` = length. For write/submit, bytes start at `words[1]`, low byte first. | Read/wait: `words[0]` = count OR `(ULMK_DEV_F_INLINE << 16)`, bytes in `words[1..5]`. Write/submit: result only. |
| More than 20 bytes | Clear the label flag; `words[0]` = address, `words[1]` = byte length. | Count or result in `words[0]`; data stays in the shared buffer. |

An address can have bit 16 set. Decode the **request** via
`label & ~ULMK_DEV_REQ_F_INLINE`, never via the address. Reserve bit 31
of all class labels. `INFO` sends `nout` in word 0; the reply starts with
status followed by the data. Class ioctl labels start at `ULMK_DEV_REQ_IOCTL`
(0x40). The client zero-fills unused words; the callback receives **six**
words, not the caller's `nargs`. On success set `args[0]` to the intended
return value, then fill outputs. A callback error overrides word 0.

For `READ`/`WAIT`, the client first checks for signed errors −16 through −1.
Otherwise it takes the low 16 bits as the count. It copies inline data for
a short request even if the reply flag is missing, or for a flagged reply
to a larger request. Both copy and return count are then limited to the
smaller of the requested length and 20. An unflagged grant reply returns
the low 16 bits without clipping. Other operations use the full status word.

### Shared buffers

For large transfers use the base of a dedicated readable/writable mapping.
The client requests a read/write [grant](api_spec.md#9-memory-api) even
for a write. The grant covers the **whole area**, not just `len`. The
handle reuses a cached range for contained requests and attempts revocation
on replacement or close. Finish outstanding work, close, then free the block.

The current client also proceeds without caching if the grant returns
`ULMK_EPERM`, for memory already visible to both parties. This does not
make a private stack or interior pointer accessible. An address embedded
in a payload (such as a framebuffer address) also needs its own access
arrangement.

## 4. Class headers

Under `../ulmk_userspace_drivers/include/ulmk/` look for `adc.h`, `can.h`,
`screen.h`, `input.h`, `gpio.h`, `pwm.h`, `uart.h`, `i2c.h` and `spi.h`.
For example, include `<ulmk/can.h>` for CAN. All nine classes provide a client,
codec and server under `classes/<class>/`. The BSP binds each instance to
hardware operations; transfers do not go through the manager.

Header availability does not imply that a board implements the class or
that a particular path exists in the image.

## 5. Writing a custom server

Keep state per instance in persistent userspace storage. The instance's
own server can run `ulmk_dev_serve()` with its callbacks. Do not insert
this loop between a PURE client and its server. Example entry fragment:

```c
static const struct ulmk_dev_ops ops = {
	.open = dm_open,
	.close = dm_close,
	.read = dm_read,
	.ioctl = dm_ioctl,
};

static void dm_server(void *arg)
{
	struct dm_instance *inst = arg;

	ulmk_dev_serve(inst->ep, &ops, inst);
	ulmk_thread_exit();
}
```

The [SDK example](../tests/sdk_suite/device_manager/root_thread.c) exercises
the generic protocol with simulated devices. It does not establish PURE
class support or validate physical hardware.

## 6. Enabling in a build

Check out `../ulmk_userspace_drivers` alongside `ulmk`. The default
`ULMK_EXTERNAL_COMPONENTS=ulmk_assymetric;ulmk_userspace_drivers` permits
discovery, not activation. Add `REQUIRES ulmk_userspace_drivers` inside
`ulmk_component_register()` and set `ULMK_DEVICES_<component_name>` for
the consuming image. For a component named `board_can_loopback`:

```cmake
set_property(GLOBAL PROPERTY ULMK_DEVICES_board_can_loopback can0)
```

`can0` selects a logical node under `/ulmk-devices` in the board DTS,
with `compatible = "ulmk,can"` for CAN. Use the path declared there at
runtime. The profile and DTS determine the selected devices and dependencies.
Exporting a physical MMIO resource does not start a server, and disabling a
logical device does not by itself revoke an exported resource.

Compare the [SDK case](../tests/sdk_suite/device_manager/Makefile) with
the [unit fixtures](../tests/device_manager_unit/) for generic protocol
tests. For packaging see [the SDK build](build_system_spec.md).

## 7. Related docs

Next: [integrate the component into an application](application_development_guide.md),
[check component packaging](component_spec.md) or
[port a board service](en/porting/index.md).
