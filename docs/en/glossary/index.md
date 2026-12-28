# Shared glossary · English / Português

[![Leia esta documentação em Português (Brasil)](../../assets/icons/pt-BR.svg)](../../pt-BR/glossary/index.md)

This vocabulary spans the kernel, applications, boards and remote firmware.
When you encounter a term in C, keep its spelling in the code.

| English | Português (Brasil) | Meaning here |
|---|---|---|
| Thread | Thread | A flow of execution with its own context. A ready thread can run; a blocked thread needs an event first. |
| Root thread | Thread inicial (root) | The first userspace thread. Starts services and decides which rights to delegate. |
| Userspace | Espaço de usuário | Where applications and drivers execute. Entering the kernel requires a defined interface. |
| System call | Chamada de sistema (syscall) | A request to the kernel, such as blocking on a notification. |
| Scheduler | Escalonador | Selects a ready thread. Selection is distinct from restoring its registers. |
| Context switch | Troca de contexto | Save enough state to resume one thread later and restore another now. |
| IPC | Comunicação entre processos | A request and reply can cross a protection boundary without giving the caller access to the device. |
| Endpoint | Endpoint | The kernel object where sender and receiver meet. It is not the server thread itself. |
| Notification | Notificação | Pending event bits. Repeated signals of one bit may merge; a bit is not an event counter. |
| Capability | Capability (permissão delegável) | An operation the thread is allowed to request. A device mapping also requires the specific resource and suitable privilege. |
| Grant | Concessão de acesso | A permission given to another thread over a region. It does not copy the data. |
| MMIO | Entrada e saída mapeadas em memória | Addresses that access device registers. Reading them can have side effects, unlike reading ordinary RAM. |
| MPU / PMP | Proteção de memória | Hardware that restricts access to regions. A hardware window is not the same thing as permission to use a region. |
| IRQ | Pedido de interrupção | A device asks for attention. Its driver can finish the work once a notification wakes it. |
| BSP | Pacote de suporte da placa | Describes and initializes one board and supplies its service implementations. |
| DTS | Fonte da árvore de dispositivos | A build input describing resources. It does not initialize the hardware. |
| SMP | Multiprocessamento simétrico | Several CPUs run one kernel. The destination CPU handles its own scheduling decisions. |
| AMP | Multiprocessamento assimétrico | Independent firmware images cooperate through a defined link. A local endpoint is not valid in the other kernel. |
| Proxy | Representante local (proxy) | A local service that forwards requests to a remote service and correlates the replies. |
| Credit | Crédito | In streaming, permission to reuse a slot after the consumer returns it. |
| Latency / jitter | Latência e variação | Latency measures an interval between two events. Jitter describes how much that interval varies. |
| WCET | Tempo de execução no pior caso | A bound under stated assumptions. The maximum of eight measurements alone is not such a bound. |
| HIL | Teste com hardware real | A test involving a physical board. A test program named silicon can also run under emulation; name the target. |

[Read the overview](../overview/index.md) · [Try a lesson](../learn/index.md)

---

[ulmk](../../../README.md) · [Editorial guide](../editorial/index.md)
