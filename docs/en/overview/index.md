# What changes when a driver has its own thread?

[![Leia esta documentação em Português (Brasil)](../../assets/icons/pt-BR.svg)](../../pt-BR/overview/index.md)

Imagine a sensor logger and a settings menu sharing a serial port. If both
write the hardware directly, the menu can change the baud rate halfway through
a sample. A mutex helps when both clients cooperate. It does not stop an
accidental write from code that never takes the mutex.

## Put one thread in charge

Give one driver access to the port. Leave the logger and menu with a way to
send requests. Each calls a small C function that packs a message. The driver
receives that message, performs the operation and replies. Only that driver
needs the port's register mapping. This exchange is **interprocess
communication**, or IPC.

![A caller waits while a server receives a request and replies through the kernel](../../assets/diagrams/ipc.en.png)

[Draw.io source](../../assets/diagrams/ipc.en.drawio)

The waiting caller uses no CPU. If the port is busy, the driver can wait for a
notification from an interrupt. The scheduler can run another ready thread in
the meantime. A notification says that something happened; it need not carry
the bytes that the driver is sending.

## Who chooses the driver?

The kernel starts a single application entry point, the *root thread*. It
receives the resources described by the board and creates the other threads.
It can give one thread permission to map the port and leave that permission
out of the others. Choosing which driver serves which clients is application
policy. Checking a mapping request is kernel work.

This distinction matters even when everything is linked into one executable
(ELF). User code normally runs from read-only executable memory. Writable user
data is not executable, but static user data may be shared. An ordinary global
variable is **not** a private buffer. For a buffer that needs separate access
rights, use a private mapping and grant the required permissions to a peer.
The available protection windows and their alignment depend on the target.

## System map

An example layout. The services and memory regions depend on the configuration.

![How a UART driver receives requests and notifications](../../diagrams/microkernel_philosophy.png)

[Draw.io source](../../diagrams/microkernel_philosophy.drawio)

## Where does the cost go?

The bitmap scheduler selects a ready priority in constant time for its fixed
priority range. That is not a bound on a complete device request: it may wait
for an interrupt, for a server or for another CPU. Keep those intervals
separate when [reading measurements](../reference/index.md).

[Try printing a line](../getting-started/index.md) or [trace the IPC path](../developer-guide/ipc.md).

---

[ulmk](../../../README.md) · [Reference](../reference/index.md) · [Glossary](../glossary/index.md)
