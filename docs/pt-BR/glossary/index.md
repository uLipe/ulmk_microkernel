# Glossário compartilhado · Português / English

[![Read this documentation in English](../../assets/icons/en.svg)](../../en/glossary/index.md)

Estes termos aparecem no kernel, nos aplicativos, nas placas e no firmware
remoto. Ao encontrar um identificador em C, mantenha a grafia do código.

| Português (Brasil) | English | Como usamos o termo |
|---|---|---|
| Thread | Thread | Fluxo de execução com contexto próprio. Uma thread pronta já pode executar; uma bloqueada ainda precisa de um evento. |
| Thread inicial (root) | Root thread | Primeira thread em userspace. Inicia serviços e decide quais permissões delegar. |
| Espaço de usuário | Userspace | Onde aplicações e drivers executam. A entrada no kernel passa por uma interface definida. |
| Chamada de sistema (syscall) | System call | Pedido ao kernel, como esperar por uma notificação. |
| Escalonador | Scheduler | Seleciona uma thread pronta. Escolher é uma etapa diferente de restaurar os registradores. |
| Troca de contexto | Context switch | Salvar o estado necessário para retomar uma thread depois e restaurar outra agora. |
| Comunicação entre processos | IPC | Um pedido e sua resposta podem atravessar uma fronteira de proteção sem dar ao cliente acesso ao dispositivo. |
| Endpoint | Endpoint | Objeto do kernel que reúne remetente e destinatário. Não é a thread do servidor. |
| Notificação | Notification | Bits de eventos pendentes. Sinais repetidos no mesmo bit podem se fundir; o bit não conta eventos. |
| Capability (permissão delegável) | Capability | Permissão para solicitar uma operação. Mapear um dispositivo também exige o recurso específico e o nível de privilégio adequado. |
| Concessão de acesso | Grant | Permissão de outra thread sobre uma região. Não é uma cópia dos dados. |
| Entrada e saída mapeadas em memória | MMIO | Endereços que acessam registradores de dispositivos. Diferentemente da RAM comum, a leitura pode ter efeitos colaterais. |
| Proteção de memória | MPU / PMP | Hardware que restringe acessos a regiões. Uma janela do hardware não é o mesmo que uma permissão de uso. |
| Pedido de interrupção | IRQ | Um dispositivo pede atendimento. Uma notificação pode acordar o driver para concluir o trabalho. |
| Pacote de suporte da placa | BSP | Descreve e inicializa uma placa e fornece a implementação dos serviços dela. |
| Fonte da árvore de dispositivos | DTS | Descrição dos recursos usada na compilação. Não inicializa o hardware. |
| Multiprocessamento simétrico | SMP | Várias CPUs executam um kernel. A CPU de destino toma as próprias decisões de escalonamento. |
| Multiprocessamento assimétrico | AMP | Imagens independentes cooperam por um canal definido. Um endpoint local não é válido no outro kernel. |
| Representante local (proxy) | Proxy | Serviço local que encaminha pedidos a outro sistema e associa cada resposta a seu pedido. |
| Crédito | Credit | Na transmissão contínua, indica que uma posição pode ser reutilizada após a devolução pelo consumidor. |
| Latência e variação | Latency / jitter | Latência mede o intervalo entre dois eventos. Jitter descreve quanto esse intervalo varia. |
| Tempo de execução no pior caso | WCET | Limite sob hipóteses declaradas. O maior de oito valores medidos não constitui, por si só, esse limite. |
| Teste com hardware real | HIL | Teste que inclui uma placa física. Um programa chamado silicon também pode rodar em emulação; identifique o alvo. |

[Leia a visão geral](../overview/index.md) · [Escolha uma aula](../learn/index.md)

---

[ulmk](../../../README.pt-BR.md) · [Guia editorial](../editorial/index.md)
