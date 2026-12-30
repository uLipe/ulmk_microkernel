# Device manager: pathname I/O and adapter protocol

[![Leia esta documentação em Português (Brasil)](assets/icons/pt-BR.svg)](device_manager_spec.pt-BR.md)

[Reference](en/reference/index.md) · [Application manual](application_development_guide.md) · [Public C API](api_spec.md)

Use `<ulmk_device.h>` when an application should know a device by name,
not by its controller or driver. Opening `/dev/input0` resolves a name and
contacts the device. Reading it subsequently costs one synchronous call to
the adapter, plus any IPC the adapter itself uses. There is no filesystem,
file offset or kernel file descriptor.

## 1. Roles

| Participant | Responsibility |
|---|---|
| [`ulmk_device_manager`](../components/ulmk_device_manager/) | Userspace registry, generic client and server loop. No product-specific operations. |
| `ulmk_apps/ulmk_device_classes` | Class IDs, request numbers, data layouts and typed C helpers. |
| Board adapter | One thread and endpoint per device instance. Translates class operations into calls to a hardware service. |
| Application | Opens a name, checks the result, uses the agreed class and closes the handle. It needs no controller header or MMIO capability. |

## 2. Runtime model

1. From the root thread, start the manager, start the hardware services and
   adapters in dependency order, then publish each ready adapter.
2. `ulmk_open` asks the registry for the endpoint, server TID, class and
   instance. It then sends `OPEN` to that endpoint. Both steps must succeed.
3. The [client](../components/ulmk_device_manager/src/client.c) calls that
   endpoint directly for all subsequent operations, including `CLOSE`.
   Even `submit` and `wait` are synchronous IPC; the class defines what
   completion means. A blocked callback delays the next request on that device.
4. Unregistering removes the name from future lookups. It does **not** close
   other clients' handles or stop the server. Arrange for clients to finish
   and close before destroying the endpoint or terminating the adapter.

## 3. Generic API (`ulmk_device.h`)

### Types

The [public header](../components/ulmk_device_manager/include/ulmk_device.h)
defines `ulmk_dev_t`: `ep`, `server`, `class` (`uint16_t`), `instance` and
`flags` (`uint8_t`), `grant_addr` and `grant_size`. The last two cache a
transfer range. Keep a separate handle per client, serialize its use and
do not copy an open handle or edit the cache. `ULMK_DEV_CLASS_NONE` is 0;
`ULMK_DEV_CLASS_ECHO` (0xFE) is for tests.

### Manager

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
Supply the **adapter's actual TID**:
it is the target for memory grants, not necessarily the hardware driver's TID.

The [registry](../components/ulmk_device_manager/src/registry.c) holds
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

With valid `ep` and `ops`, the [server loop](../components/ulmk_device_manager/src/serve.c)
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

## 4. Class contracts (policy)

These are conventions in `ulmk_apps/ulmk_device_classes/include/`, not
devices automatically present on every board. A request number can mean
different things in different classes.

| Header | Example name | Contract |
|---|---|---|
| `ulmk_device_display.h` | `/dev/disp0` | Geometry via `INFO`, `GET_FB` and `ON` via ioctl, present via write |
| `ulmk_device_input.h` | `/dev/input0` | Read a `struct ulmk_input_event` |
| `ulmk_device_can.h` | `/dev/can0` | Send/receive `struct ulmk_can_frame` |
| `ulmk_device_pwm.h` | `/dev/pwm0` | Configure channel, set duty and enable via ioctl |
| `ulmk_device_adc.h` | `/dev/adc0` | Configure/select channel, read a sample |
| `ulmk_device_gpio.h` | `/dev/gpio0` | Configure and get via ioctl, set via write |

## 5. Writing a DM adapter (board)

Keep device state per instance in persistent userspace storage. From root,
start the underlying driver, create the adapter endpoint, spawn its server
and check each result before registration. Do not start a driver while
servicing a blocked client. The adapter calls the driver's **IPC client**;
only the hardware server touches registers.

A typical adapter entry uses an instance passed as `arg` and callbacks
declared by the adapter:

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

The TC275 Lite and Witte Linum BSPs no longer register hardware with this
component. Start the native drivers from the root thread and use their IPC
clients. The independent SDK case uses `ulmk_dev_serve` for echo. Its display
and input servers implement the wire protocol independently.

## 6. Enabling in a build

Declare `REQUIRES ulmk_device_manager` in the consuming component. Add
`ulmk_device_classes` for the external helpers. Enable the dependencies
along with your root component. The [manager manifest](../components/ulmk_device_manager/CMakeLists.txt)
defaults to `OFF` in source builds. [SDK packaging](../tools/sdk_build.sh)
enables it and ships `include/component/ulmk_device_manager/ulmk_device.h`
and `lib/libulmk_comp_ulmk_device_manager_<tag>.a`. Add that include
directory and put the archive in the SDK link group. Supply class headers
separately. The [SDK case Makefile](../tests/sdk_suite/device_manager/Makefile)
links the packaged component and falls back to test-only class headers when
the application tree is absent. [Unit tests](../tests/device_manager_unit/)
exercise both server loops with mock IPC and independent message vectors.

## 7. Related docs

Next: [integrate the component into an application](application_development_guide.md),
[check component packaging](component_spec.md) or
[port a board service](en/porting/index.md).
