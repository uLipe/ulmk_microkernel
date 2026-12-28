# From a greeting to a service

[![Leia esta documentação em Português (Brasil)](../../assets/icons/pt-BR.svg)](../../pt-BR/user-guide/index.md)

You have already run a program that finishes. A device server, by contrast,
must be ready for the next request. Before you write one, decide who starts
it, what it can touch and what happens to a client while it waits.

## 1. Choose the entry point

Open the [component registration](../../../components/hello_world/CMakeLists.txt).
`SOURCES` includes both the application and its startup code. `ROOT_THREAD`
marks the component that supplies `ulmk_root_thread()`. A second service can
live in the same image without defining another root. Give it an initialization
function and call that function from the existing root after its dependencies.
Do not add a `main()`.

For a concrete change, make a copy of `components/hello_world` under
`components/` and give its `NAME` a distinct value such as `my_console`. Use
the [first build](../getting-started/index.md) with `--component my_console`
instead of `--component hello_world`. Keep `--no-components`: the two copies
define the same entry point. Change the text in the copy and verify the new
line. [Component registration](../../component_spec.md) explains discovery
and how to split a reusable service from its startup code.

## 2. Choose what to delegate

The thread attributes in [the public header](../../../include/ulmk/microkernel.h)
let you make that choice at creation. Before giving out the ID or waiting for
the thread, check both failure results of `ulmk_thread_create()`:
`tid == ULMK_TID_INVALID` and `(int32_t)tid == ULMK_EPERM`. The latter means
the caller lacked permission to create the thread.

| Intention | What to put in the attributes |
|---|---|
| An ordinary client with no delegated capabilities | `ULMK_PRIV_USER`, `.caps = ULMK_CAP_NONE`, `.resource_mask = 0` |
| A driver for one register bank | `ULMK_PRIV_DRIVER`, the required operation flags including `ULMK_CAP_MAP_PERIPH`, and the resource bit for that bank |
| Inherit from the creator | Both masks zero. Existing areas follow the inheritance rules; user threads do not inherit MMIO mappings. |

Zero-initializing these fields is **not** a request for an empty permission
set. The kernel checks a requested subset against the creator. Having a
resource descriptor tells you what exists, not whether you may use it.

## 3. Choose how to move the data

For a short request, use an endpoint: the caller sends a message and waits for
a reply. For “the transfer finished”, use a notification. For a buffer, grant
access before notifying the other thread. A pointer by itself only names a
location. Decide who may write to it and wait for the last user before
revoking access or freeing it.

In the [working buffer example](../../../tests/sdk_suite/mem_grant/root_thread.c),
compare `g_shared = page` with `ulmk_mem_grant()`. The former publishes an
address. The latter allows a peer created without inherited areas to use it.
The peer writes a different value back. This lets the owner check the whole
exchange, not just the return code of a syscall.

## 4. Make the failure visible

Test the successful request, an invalid destination and the end of the
server's lifetime. If the service never started, report that at startup;
otherwise a client that waits forever may look like a scheduler failure.
Keep the device registers on the server side even while debugging.

[Build an application](../../application_development_guide.md) ·
[Find a service by name](../../device_manager_spec.md) ·
[Follow a call inside the kernel](../developer-guide/index.md)

---

[ulmk](../../../README.md) · [Reference](../reference/index.md) · [Glossary](../glossary/index.md)
